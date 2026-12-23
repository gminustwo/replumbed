// The program's side of the recompiled game code.
//
// Several overlays are linked at the same addresses, so an address alone does not
// identify code. A chunk is only entered after its bytes have been compared with what
// is in emulated memory, and every recompiled instruction re-checks its own opcode, so
// a stale chunk can never execute the wrong instruction. Anything not covered (the
// BIOS, code not found by tools/discover.py, code not yet loaded) runs on the
// interpreter.
//
// The dispatcher and the memory helpers are adapted from ssrecomp's runtime/recomp_rt.cpp
// and runtime/recomp_mem.cpp (GPL-3.0-or-later, https://github.com/ClickingMaster/ssrecomp).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "rc_host.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "NDS.h"
#include "ARM.h"
#include "ARMInterpreter.h"
#include "rc_abi.h"

using namespace melonDS;

#pragma GCC diagnostic ignored "-Winvalid-offsetof"

namespace
{
// ---------------------------------------------------------------- layout

struct LayoutField { const char* name; size_t value; };

std::vector<LayoutField> Layout()
{
    return {
        {"RC_OFF_Cycles", offsetof(ARM, Cycles)},
        {"RC_OFF_StopExecution", offsetof(ARM, StopExecution)},
        {"RC_OFF_CodeCycles", offsetof(ARM, CodeCycles)},
        {"RC_OFF_DataCycles", offsetof(ARM, DataCycles)},
        {"RC_OFF_R", offsetof(ARM, R)},
        {"RC_OFF_CPSR", offsetof(ARM, CPSR)},
        {"RC_OFF_CurInstr", offsetof(ARM, CurInstr)},
        {"RC_OFF_NextInstr", offsetof(ARM, NextInstr)},
        {"RC_OFF_CodeMemMem", offsetof(ARM, CodeMem) + offsetof(MemRegion, Mem)},
        {"RC_OFF_CodeMemMask", offsetof(ARM, CodeMem) + offsetof(MemRegion, Mask)},
        {"RC_OFF_ITCMSize", offsetof(ARMv5, ITCMSize)},
        {"RC_OFF_RegionCodeCycles", offsetof(ARMv5, RegionCodeCycles)},
        {"RC_OFF_ITCM", offsetof(ARMv5, ITCM)},
        {"RC_ITCM_PHYSICAL_SIZE", ITCMPhysicalSize},
        {"RC_NDS_OFF_ARM9Timestamp", offsetof(NDS, ARM9Timestamp)},
        {"RC_NDS_OFF_ARM9Target", offsetof(NDS, ARM9Target)},
        {"RC_SIZEOF_POINTER", sizeof(void*)},
    };
}

uint32_t HashLayout()
{
    uint32_t h = 2166136261u;
    auto mix = [&](uint64_t v) { for (int i = 0; i < 8; i++) { h ^= (uint8_t)(v >> (8 * i)); h *= 16777619u; } };
    mix(RC_ABI_VERSION);
    for (const LayoutField& f : Layout()) { for (const char* c = f.name; *c; c++) mix((uint8_t)*c); mix(f.value); }
    return h;
}

// ---------------------------------------------------------------- the game library

const RcGameInfo* game = nullptr;
// The oldest recompiler (tools/recomp.py GENERATOR) whose libraries have every patch point the
// program sets (4: the sprite writers' left edges, the bottom screen's, the intro's stops).
const int kMinGenerator = 4;
std::string gameDescription;
#ifdef _WIN32
HMODULE gameLib = nullptr;
#else
void* gameLib = nullptr;
#endif

const u32 kMainBase = 0x02000000, kMainEnd = 0x02400000;
const u32 kItcmBase = 0x01FF8000, kItcmEnd = 0x02000000;
const u32 kBiosBase = 0xFFFF0000, kBiosEnd = 0xFFFF1000;

// Chunk index + 1 for every halfword of executable address space; 0 means nothing stamped.
std::vector<u32> viewMain, viewItcm, viewBios;
// After a failed byte comparison, skip this many lookups before comparing again.
std::vector<u8> retryDelay;
// The last frame in which each section's recompiled code ran (where the game is: its overlays).
std::vector<u32> sectionLastFrame;
rc::Stats stats;
u32 frame = 1;
volatile uint8_t singleStep = 0;

// Addresses where Miss found no chunk, so that code run there by the interpreter does
// not search every section again for each instruction. An entry lasts a few frames, after
// which the address is looked up again (code may have been loaded there).
struct NoChunk { u32 key; u32 until; };
NoChunk noChunk[4096];
const u32 kNoChunkFrames = 4;
inline NoChunk& NoChunkSlot(u32 key) { return noChunk[(key ^ (key >> 12)) & 4095]; }

// Code run without a chunk: (section index << 32) | address | thumb.
std::mutex missedLock;
std::unordered_set<uint64_t> missed;
std::string missedPath;
u32 lastMiss = 0;
const size_t kMaxMissed = 200000;

inline u32* ViewSlot(u32 addr)
{
    if (addr >= kMainBase && addr < kMainEnd) return &viewMain[(addr - kMainBase) >> 1];
    if (addr >= kItcmBase && addr < kItcmEnd) return &viewItcm[(addr - kItcmBase) >> 1];
    if (addr >= kBiosBase && addr < kBiosEnd) return &viewBios[(addr - kBiosBase) >> 1];
    return nullptr;
}

const u8* GuestPtr(ARMv5* cpu, u32 addr)
{
    if (addr >= kBiosBase) return cpu->NDS.GetARM9BIOS().data() + (addr - kBiosBase);
    if (addr >= kMainBase) return cpu->NDS.MainRAM + (addr & cpu->NDS.MainRAMMask);
    return cpu->ITCM + (addr & (ITCMPhysicalSize - 1));
}

void Stamp(u32 id)
{
    const RcChunk& c = game->chunks[id];
    for (u32 a = c.start; a < c.end; a += 2)
        if (u32* slot = ViewSlot(a)) *slot = id + 1;
    stats.stamps++;
}

void Evict(u32 id)
{
    const RcChunk& c = game->chunks[id];
    for (u32 a = c.start; a < c.end; a += 2)
        if (u32* slot = ViewSlot(a))
            if (*slot == id + 1) *slot = 0;
    stats.evictions++;
}

// Finds a chunk whose code is really present at addr and stamps it. Returns chunk index + 1, or 0.
u32 Miss(ARMv5* cpu, u32 addr, bool thumb)
{
    for (u32 s = 0; s < game->num_sections; s++)
    {
        const RcSection& sec = game->sections[s];
        if (addr < sec.base || addr >= sec.base + sec.size || !sec.num_chunks) continue;

        u32 lo = sec.first_chunk, hi = sec.first_chunk + sec.num_chunks;
        while (lo < hi)
        {
            u32 mid = (lo + hi) / 2;
            if (game->chunks[mid].end <= addr) lo = mid + 1;
            else hi = mid;
        }
        if (lo >= sec.first_chunk + sec.num_chunks) continue;
        const RcChunk& c = game->chunks[lo];
        if (addr < c.start || (bool)c.thumb != thumb) continue;

        if (retryDelay[lo])
        {
            retryDelay[lo]--;
            continue;
        }
        if (memcmp(sec.image + (c.start - sec.base), GuestPtr(cpu, c.start), c.end - c.start) != 0)
        {
            retryDelay[lo] = 255;
            continue;
        }
        Stamp(lo);
        return lo + 1;
    }
    return 0;
}

// The game ran code at addr that no chunk covers: remember in which section it is (the
// one whose bytes are in memory there), for the next build of the library.
void RecordMissed(ARMv5* cpu, u32 addr, bool thumb)
{
    const u32 step = thumb ? 2 : 4;
    const bool start = addr != lastMiss + step;
    lastMiss = addr;
    if (!start) return;
    const u32 len = 16;
    for (u32 s = 0; s < game->num_sections; s++)
    {
        const RcSection& sec = game->sections[s];
        if (addr < sec.base || addr + len > sec.base + sec.size) continue;
        if (memcmp(sec.image + (addr - sec.base), GuestPtr(cpu, addr), len) != 0) continue;
        std::lock_guard<std::mutex> lock(missedLock);
        if (missed.size() < kMaxMissed) missed.insert(((uint64_t)s << 32) | addr | (thumb ? 1 : 0));
        return;
    }
}

void BailCommon(u32 addr)
{
    stats.guardFails++;
    if (u32* slot = ViewSlot(addr))
        if (*slot) Evict(*slot - 1);
}

// ---------------------------------------------------------------- host functions

// ARMv5::JumpTo(addr), without restorecpsr. Identical to the function in ARM.cpp.
inline u32 CodeRead32(ARMv5* cpu, u32 addr, bool branch) { return cpu->CodeRead32(addr, branch); }

void HostJump(void* c, u32 addr)
{
    ARMv5* cpu = (ARMv5*)c;
    u32 oldregion = cpu->R[15] >> 24;
    u32 newregion = addr >> 24;
    cpu->RegionCodeCycles = cpu->MemTimings[addr >> 12][0];
    if (addr & 0x1)
    {
        addr &= ~0x1u;
        cpu->R[15] = addr + 2;
        if (newregion != oldregion) cpu->SetupCodeMem(addr);
        if (addr & 0x2)
        {
            cpu->NextInstr[0] = CodeRead32(cpu, addr - 2, true) >> 16;
            cpu->Cycles += cpu->CodeCycles;
            cpu->NextInstr[1] = CodeRead32(cpu, addr + 2, false);
            cpu->Cycles += cpu->CodeCycles;
        }
        else
        {
            cpu->NextInstr[0] = CodeRead32(cpu, addr, true);
            cpu->NextInstr[1] = cpu->NextInstr[0] >> 16;
            cpu->Cycles += cpu->CodeCycles;
        }
        cpu->CPSR |= 0x20;
    }
    else
    {
        addr &= ~0x3u;
        cpu->R[15] = addr + 4;
        if (newregion != oldregion) cpu->SetupCodeMem(addr);
        cpu->NextInstr[0] = CodeRead32(cpu, addr, true);
        cpu->Cycles += cpu->CodeCycles;
        cpu->NextInstr[1] = CodeRead32(cpu, addr + 4, false);
        cpu->Cycles += cpu->CodeCycles;
        cpu->CPSR &= ~0x20u;
    }
    if (__builtin_expect(!(cpu->PU_Map[addr >> 12] & 0x04), 0))
    {
        cpu->PrefetchAbort();
        return;
    }
    cpu->NDS.MonitorARM9Jump(addr);
}

uint32_t HostCodeRead32(void* c, uint32_t addr, int branch) { return ((ARMv5*)c)->CodeRead32(addr, branch != 0); }

// The data accesses: what ARMv5::DataRead32 and the others do (CP15.cpp), with the TCMs
// and main RAM handled here; everything else, and a protection fault, goes to the
// function itself, so the result is always the same. Main RAM is what NDS::ARM9Read32
// and ARM9Write32 read and write there (no JIT in this build).
#define RC_DATA_FAST(perm, timing, mask, ACCESS, SLOW) \
    ARMv5* cpu = (ARMv5*)c; \
    if (__builtin_expect(!(cpu->PU_Map[addr >> 12] & (perm)), 0)) { SLOW; return; } \
    cpu->DataRegion = addr; \
    u32 a = addr & ~(u32)(mask); \
    u8* p; \
    if (a < cpu->ITCMSize) { cpu->DataCycles = 1; p = &cpu->ITCM[a & (ITCMPhysicalSize - 1)]; } \
    else if ((a & cpu->DTCMMask) == cpu->DTCMBase) { cpu->DataCycles = 1; p = &cpu->DTCM[a & (DTCMPhysicalSize - 1)]; } \
    else if ((a >> 24) == 0x02) { p = &cpu->NDS.MainRAM[a & cpu->NDS.MainRAMMask]; cpu->DataCycles = cpu->MemTimings[a >> 12][timing]; } \
    else { SLOW; return; } \
    ACCESS;

void HostDr32(void* c, u32 addr, u32* val) { RC_DATA_FAST(0x01, 2, 3, *val = *(u32*)p, cpu->ARMv5::DataRead32(addr, val)) }
void HostDr16(void* c, u32 addr, u32* val) { RC_DATA_FAST(0x01, 1, 1, *val = *(u16*)p, cpu->ARMv5::DataRead16(addr, val)) }
void HostDr8(void* c, u32 addr, u32* val) { RC_DATA_FAST(0x01, 1, 0, *val = *p, cpu->ARMv5::DataRead8(addr, val)) }
void HostDw32(void* c, u32 addr, u32 val) { RC_DATA_FAST(0x02, 2, 3, *(u32*)p = val, cpu->ARMv5::DataWrite32(addr, val)) }
void HostDw16(void* c, u32 addr, u16 val) { RC_DATA_FAST(0x02, 1, 1, *(u16*)p = val, cpu->ARMv5::DataWrite16(addr, val)) }
void HostDw8(void* c, u32 addr, u8 val) { RC_DATA_FAST(0x02, 1, 0, *p = val, cpu->ARMv5::DataWrite8(addr, val)) }

// The sequential accesses of LDM and STM after the first: no protection check, cycles added.
#define RC_DATA_FAST_S(ACCESS, SLOW) \
    ARMv5* cpu = (ARMv5*)c; \
    u32 a = addr & ~3u; \
    u8* p; \
    if (a < cpu->ITCMSize) { cpu->DataCycles += 1; p = &cpu->ITCM[a & (ITCMPhysicalSize - 1)]; } \
    else if ((a & cpu->DTCMMask) == cpu->DTCMBase) { cpu->DataCycles += 1; p = &cpu->DTCM[a & (DTCMPhysicalSize - 1)]; } \
    else if ((a >> 24) == 0x02) { p = &cpu->NDS.MainRAM[a & cpu->NDS.MainRAMMask]; cpu->DataCycles += cpu->MemTimings[a >> 12][3]; } \
    else { SLOW; return; } \
    ACCESS;

void HostDr32s(void* c, u32 addr, u32* val) { RC_DATA_FAST_S(*val = *(u32*)p, cpu->ARMv5::DataRead32S(addr, val)) }
void HostDw32s(void* c, u32 addr, u32 val) { RC_DATA_FAST_S(*(u32*)p = val, cpu->ARMv5::DataWrite32S(addr, val)) }

void HostBailArm(void* c, u32 section)
{
    ARMv5* cpu = (ARMv5*)c;
    u32 addr = cpu->R[15] - 8;
    if (cpu->CheckCondition(cpu->CurInstr >> 28))
    {
        u32 icode = ((cpu->CurInstr >> 4) & 0xF) | ((cpu->CurInstr >> 16) & 0xFF0);
        ARMInterpreter::ARMInstrTable[icode](cpu);
    }
    else if ((cpu->CurInstr & 0xFE000000) == 0xFA000000)
        ARMInterpreter::A_BLX_IMM(cpu);
    else
        cpu->AddCycles_C();
    (void)section;
    BailCommon(addr);
}

void HostBailThumb(void* c, u32 section)
{
    ARMv5* cpu = (ARMv5*)c;
    u32 addr = cpu->R[15] - 4;
    u32 icode = (cpu->CurInstr >> 6) & 0x3FF;
    ARMInterpreter::THUMBInstrTable[icode](cpu);
    (void)section;
    BailCommon(addr);
}

void HostBlxImm(void* c) { ARMInterpreter::A_BLX_IMM((ARM*)(ARMv5*)c); }

// ---------------------------------------------------------------- hooks

struct HookEntry
{
    rc::Hook hook;
    uint64_t runs = 0;
};
std::vector<HookEntry> hooks;
std::atomic<size_t> hookCount{0};
u32 hookBits[65536 / 32];   // (address >> 1) & 0xFFFF of every hook: most PCs are ruled out here

bool RunHook(ARMv5* cpu, u32 at, bool thumb)
{
    for (HookEntry& e : hooks)
    {
        if (e.hook.addr != at || e.hook.thumb != thumb) continue;
        const u8* code = GuestPtr(cpu, at);
        if (memcmp(code, e.hook.guard.data(), e.hook.guard.size() * 4) != 0) continue;   // another overlay there
        e.runs++;
        if (e.hook.passThrough)
        {
            e.hook.fn(cpu);
            return false;   // (the function itself runs next)
        }
        cpu->Cycles += 16;   // (about what a short function costs; exact timing is not kept here)
        e.hook.fn(cpu);
        return true;
    }
    return false;
}

RcHostApi hostApi;
volatile uint32_t patchValues[RC_VALUE_COUNT];

#ifdef _WIN32
std::wstring Widen(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}
#endif
}

namespace melonDS
{
// Called by the core's ARM9 loop in place of interpreting one instruction (ARM.cpp).
// Returns false if there is no recompiled code for the current PC.
bool RecompRun(ARMv5* cpu)
{
    // A game function replaced by C (checked first: with an interrupt waiting, the interpreter
    // would run the function's first instruction and the hook would be missed).
    if (__builtin_expect(hookCount != 0, 0))
    {
        const bool t = (cpu->CPSR & 0x20) != 0;
        const u32 at = cpu->R[15] - (t ? 2 : 4);
        const u32 bit = (at >> 1) & 0xFFFF;
        if ((hookBits[bit >> 5] & (1u << (bit & 31))) && RunHook(cpu, at, t)) return true;
    }
    // An interrupt raised between two time slices is taken after the next instruction. A
    // chunk checks for one only after instructions that call something (the others cannot
    // raise one), so with one already waiting the interpreter runs this instruction.
    if (__builtin_expect(cpu->IRQ && !(cpu->CPSR & 0x80), 0))
    {
        stats.interpreted++;
        stats.interpretedIrq++;
        return false;
    }
    bool thumb = (cpu->CPSR & 0x20) != 0;
    u32 addr = cpu->R[15] - (thumb ? 2 : 4);
    u32* slot = ViewSlot(addr);
    if (!slot)
    {
        stats.interpreted++;
        if (addr >= kBiosBase) stats.interpretedBios++;
        return false;
    }
    u32 id = *slot;
    if (!id || (bool)game->chunks[id - 1].thumb != thumb)
    {
        NoChunk& known = NoChunkSlot(addr | thumb);
        if (known.key == (addr | thumb) && known.until >= frame)
        {
            stats.interpreted++;
            if (addr >= kBiosBase) stats.interpretedBios++;
            return false;
        }
        id = Miss(cpu, addr, thumb);
        if (!id)
        {
            known.key = addr | thumb;
            known.until = frame + kNoChunkFrames;
            stats.interpreted++;
            if (addr >= kBiosBase) stats.interpretedBios++;
            if (!missedPath.empty()) RecordMissed(cpu, addr, thumb);
            return false;
        }
    }
    stats.dispatches++;
    sectionLastFrame[game->chunks[id - 1].section] = frame;
    game->chunks[id - 1].fn(cpu, &cpu->NDS, addr);
    return true;
}
}

namespace rc
{
void AddHook(const Hook& h)
{
    hooks.push_back({h, 0});
    const u32 bit = (h.addr >> 1) & 0xFFFF;
    hookBits[bit >> 5] |= 1u << (bit & 31);
    hookCount = hooks.size();
}

void RemoveHooks()
{
    hooks.clear();
    memset(hookBits, 0, sizeof hookBits);
    hookCount = 0;
}

void SetValue(int slot, uint32_t value)
{
    if (slot >= 0 && slot < RC_VALUE_COUNT) patchValues[slot] = value;
}

uint32_t Read32(melonDS::ARMv5* cpu, uint32_t addr)
{
    u32 v = 0;
    HostDr32(cpu, addr, &v);
    return v;
}

void Write32(melonDS::ARMv5* cpu, uint32_t addr, uint32_t value) { HostDw32(cpu, addr, value); }

void Return(melonDS::ARMv5* cpu) { HostJump(cpu, cpu->R[14]); }

std::string TakeHookCounts()
{
    std::string out;
    for (HookEntry& e : hooks)
    {
        if (!out.empty()) out += ", ";
        out += std::string(e.hook.name) + " " + std::to_string(e.runs);
        e.runs = 0;
    }
    return out;
}

uint32_t LayoutHash() { return HashLayout(); }

bool WriteLayout(const std::string& path)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fprintf(f, "/* Written by the program (--write-layout): where its melonDS keeps what the game\n"
               "   library reads. A library built with other values is refused. */\n"
               "#ifndef RC_LAYOUT_H\n#define RC_LAYOUT_H\n");
    for (const LayoutField& fld : Layout()) fprintf(f, "#define %s %zu\n", fld.name, fld.value);
    fprintf(f, "#define RC_LAYOUT_HASH 0x%08Xu\n#endif\n", HashLayout());
    return fclose(f) == 0;
}

bool LoadGame(const std::string& path, const std::string& romSha1, std::string& why)
{
    UnloadGame();
#ifdef _WIN32
    HMODULE lib = LoadLibraryW(Widen(path).c_str());
    if (!lib) { why = "could not load " + path + " (error " + std::to_string(GetLastError()) + ")"; return false; }
    auto init = (RcGameInitFn)(void*)GetProcAddress(lib, RC_GAME_INIT_NAME);
    auto drop = [&] { FreeLibrary(lib); };
#else
    void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) { why = std::string("could not load ") + path + ": " + dlerror(); return false; }
    auto init = (RcGameInitFn)dlsym(lib, RC_GAME_INIT_NAME);
    auto drop = [&] { dlclose(lib); };
#endif
    // (one that is refused is let go, so that the setup can build it again in its place)
    if (!init) { why = path + " is not a game library"; drop(); return false; }

    hostApi.abi_version = RC_ABI_VERSION;
    hostApi.values = patchValues;
    hostApi.layout_hash = HashLayout();
    hostApi.arm_handlers = (const RcHandler*)(void*)ARMInterpreter::ARMInstrTable;
    hostApi.thumb_handlers = (const RcHandler*)(void*)ARMInterpreter::THUMBInstrTable;
    hostApi.a_blx_imm = HostBlxImm;
    hostApi.code_read32 = HostCodeRead32;
    hostApi.jump = HostJump;
    hostApi.dr32 = HostDr32;
    hostApi.dr16 = HostDr16;
    hostApi.dr8 = HostDr8;
    hostApi.dw32 = HostDw32;
    hostApi.dw16 = HostDw16;
    hostApi.dw8 = HostDw8;
    hostApi.dr32s = HostDr32s;
    hostApi.dw32s = HostDw32s;
    hostApi.bail_arm = HostBailArm;
    hostApi.bail_thumb = HostBailThumb;
    hostApi.single_step = &singleStep;

    const RcGameInfo* info = init(&hostApi);
    if (!info) { why = "the game library did not start"; drop(); return false; }
    if (info->abi_version != RC_ABI_VERSION || info->layout_hash != hostApi.layout_hash)
    {
        why = "the game library was built for another version of the program; build it again";
        drop();
        return false;
    }
    {
        // (the recompiler's version, at the end of "nsmb-ds-recomp recomp.py N": a library from an
        // older one lacks patch points the program sets)
        const char* g = info->generator ? info->generator : "";
        const char* sp = strrchr(g, ' ');
        if (!sp || atoi(sp + 1) < kMinGenerator)
        {
            why = std::string("the game library was built by an older recompiler (") + g + "); build it again";
            drop();
            return false;
        }
    }
    if (romSha1 != info->rom_sha1)
    {
        why = "the game library was built from a different ROM (" + std::string(info->rom_sha1) + ")";
        drop();
        return false;
    }
    game = info;
    gameLib = lib;
    char buf[256];
    snprintf(buf, sizeof buf, "%u instructions in %u chunks, %u sections (%s)", info->num_instructions,
             info->num_chunks, info->num_sections, info->generator);
    gameDescription = buf;
    Reset();
    return true;
}

bool Loaded() { return game != nullptr; }

void UnloadGame()
{
    if (!gameLib) return;
    game = nullptr;
    gameDescription.clear();
#ifdef _WIN32
    FreeLibrary(gameLib);
#else
    dlclose(gameLib);
#endif
    gameLib = nullptr;
}

void FlushCode()
{
    if (!game) return;
    viewMain.assign(viewMain.size(), 0);
    viewItcm.assign(viewItcm.size(), 0);
    viewBios.assign(viewBios.size(), 0);
    retryDelay.assign(game->num_chunks, 0);
    memset(noChunk, 0, sizeof(noChunk));
    lastMiss = 0;
}

void Attach(NDS& nds, bool enable) { nds.ARM9.RecompEnable = enable && game; }

void Reset()
{
    viewMain.assign((kMainEnd - kMainBase) >> 1, 0);
    viewItcm.assign((kItcmEnd - kItcmBase) >> 1, 0);
    viewBios.assign((kBiosEnd - kBiosBase) >> 1, 0);
    retryDelay.assign(game ? game->num_chunks : 0, 0);
    sectionLastFrame.assign(game ? game->num_sections : 0, 0);
    stats = Stats();
    memset(noChunk, 0, sizeof(noChunk));
    lastMiss = 0;
}

void SetMissedFile(const std::string& path) { missedPath = path; }

void WriteMissed()
{
    if (missedPath.empty() || !game) return;
    std::vector<uint64_t> list;
    {
        std::lock_guard<std::mutex> lock(missedLock);
        list.assign(missed.begin(), missed.end());
    }
    if (list.empty()) return;
    // Added to what earlier sessions wrote (the next build reads them all).
    std::unordered_set<std::string> lines;
    if (FILE* in = fopen(missedPath.c_str(), "rb"))
    {
        char line[128];
        while (fgets(line, sizeof line, in))
        {
            std::string s(line);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (!s.empty()) lines.insert(s);
        }
        fclose(in);
    }
    for (uint64_t m : list)
    {
        char line[128];
        snprintf(line, sizeof line, "%s %08X %u", game->sections[m >> 32].name, (u32)m & ~1u, (u32)(m & 1));
        lines.insert(line);
    }
    std::vector<std::string> sorted(lines.begin(), lines.end());
    std::sort(sorted.begin(), sorted.end());
    std::string tmp = missedPath + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    for (const std::string& s : sorted) fprintf(f, "%s\n", s.c_str());
    fclose(f);
    remove(missedPath.c_str());
    rename(tmp.c_str(), missedPath.c_str());
}

void NewFrame() { frame++; }

std::vector<std::string> RecentOverlays(uint32_t frames)
{
    std::vector<std::string> out;
    if (!game) return out;
    for (u32 s = 0; s < game->num_sections; s++)
        if (!strncmp(game->sections[s].name, "ov", 2) && sectionLastFrame[s] && sectionLastFrame[s] + frames > frame)
            out.push_back(game->sections[s].name);
    return out;
}
void SetSingleStep(bool on) { singleStep = on ? 1 : 0; }
const Stats& GetStats() { return stats; }
std::string Describe() { return gameDescription; }
}
