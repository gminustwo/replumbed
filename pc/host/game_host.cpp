#include "game_host.h"
#include "asia.h"
#include "europe.h"
#include "host_parts.h"
#include "own_game.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <exception>
#include <stdexcept>
#include <unordered_map>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libkern/OSCacheControl.h>
#include <sys/ucontext.h>
#else
#include <sys/syscall.h>
#include <ucontext.h>
#endif
#ifdef __ANDROID__
#include <android/sharedmem.h>
#endif
#endif

#include <zlib.h>

#include "NDS.h"

using namespace melonDS;

#ifdef __x86_64__
#define SYSV __attribute__((sysv_abi))
#else
#include "arm64_access.h"
#define SYSV
#endif

// ---------------------------------------------------------------- the switch between the console's side and the game's
// The console's side keeps on its stack what a function has to keep, and in Windows the bounds of the stack that it knows.
// PC_call and PC_giveBack of pc/game/Context.S are the other half: the game comes back to nsmb_leave.
#ifdef __aarch64__
#ifdef __APPLE__
#define SYMBOL "_"
#else
#define SYMBOL ""
#endif
// (where to keep the console's stack, where the game's is, where the DS's memory begins: x28 while the game runs)
asm(R"(
    .text
    .balign 4
    .globl )" SYMBOL R"(nsmb_enter
)" SYMBOL R"(nsmb_enter:
    sub sp, sp, #160
    stp x29, x30, [sp]
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mov x9, sp
    str x9, [x0]
    mov x28, x2
    ldr x9, [x1]
    add x9, x28, x9
    mov sp, x9
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldr x23, [sp, #48]
    ldp x29, x30, [sp], #64
    ret

    .globl )" SYMBOL R"(nsmb_leave
)" SYMBOL R"(nsmb_leave:
    ldp x29, x30, [sp]
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    add sp, sp, #160
    ret
)");
#elif defined(_WIN32)
asm(R"(
    .text
    .globl nsmb_enter
nsmb_enter:                         # (where to keep the console's stack, where the game's is, the bounds of the game's stacks)
    pushq %rbx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushq %gs:0x08
    pushq %gs:0x10
    subq $168, %rsp
    movups %xmm6, 0(%rsp)
    movups %xmm7, 16(%rsp)
    movups %xmm8, 32(%rsp)
    movups %xmm9, 48(%rsp)
    movups %xmm10, 64(%rsp)
    movups %xmm11, 80(%rsp)
    movups %xmm12, 96(%rsp)
    movups %xmm13, 112(%rsp)
    movups %xmm14, 128(%rsp)
    movups %xmm15, 144(%rsp)
    movq %rsp, (%rcx)
    movq (%rdx), %rsp
    movq %r8, %gs:0x10
    movq %r9, %gs:0x08
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret

    .globl nsmb_leave
nsmb_leave:
    movups 0(%rsp), %xmm6
    movups 16(%rsp), %xmm7
    movups 32(%rsp), %xmm8
    movups 48(%rsp), %xmm9
    movups 64(%rsp), %xmm10
    movups 80(%rsp), %xmm11
    movups 96(%rsp), %xmm12
    movups 112(%rsp), %xmm13
    movups 128(%rsp), %xmm14
    movups 144(%rsp), %xmm15
    addq $168, %rsp
    popq %gs:0x10
    popq %gs:0x08
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rbx
    ret
)");
#else
asm(R"(
    .text
    .globl nsmb_enter
nsmb_enter:                         # (where to keep the console's stack, where the game's is)
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $8, %rsp                   # (what is called from the game wants the stack at a multiple of 16)
    movq %rsp, (%rdi)
    movq (%rsi), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret

    .globl nsmb_leave
nsmb_leave:
    addq $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
)");
#endif
extern "C" void nsmb_enter(uint64_t* consoleStack, const uint64_t* gameStack, uint64_t limit, uint64_t base);
extern "C" void nsmb_leave();

namespace
{
// ---------------------------------------------------------------- memory

constexpr u32 kItcm = 0x01FF0000, kMain = 0x02000000, kMainSize = 0x400000, kDtcm = 0x027E0000, kShared = 0x027F0000;
constexpr u32 kHardware = 0x04000000, kHardwareEnd = 0x0A000000;
constexpr u32 kMore = kMain + kMainSize, kMoreSize = 0x3E0000;         // the main memory once more, as on the DS, or more of it
constexpr u32 kArena = 0x021901E0;              // the game's own memory starts here; below it the program's variables
constexpr u32 kStacks = 0x0C000000, kStackSize = 0x40000, kStackCount = 32, kScratch = 0x80000;
constexpr u32 kWatch = kStacks + kStackSize * kStackCount + kScratch, kWatchSize = 0x2000;      // the variables of pc/game (tools/pc/build.py: WATCH_SIZE)
constexpr u32 kStackRegion = kStackSize * kStackCount + kScratch + kWatchSize + resources::kResourceSpace;
constexpr u32 kCode = 0x10000000, kCodeSize = 0x800000;
constexpr u32 kBios = 0xFFFF0000;               // the Nintendo logo is read there

template <class T> T* Ptr(u64 address) { return (T*)(uintptr_t)(game::Base + address); }

struct Shared                   // PCShared of decomp/include/PC/Port.hpp
{
    u32 irq, spin, frame, turnOver;
    u32 values[60];
    game::SpriteOwner sprites[2][128];
};

struct Module
{
    u32 textStart, textEnd, dataStart, dataEnd, bssStart, bssEnd, initStart, initEnd;
};

struct Overlay
{
    u32 id, ram, size, bss, initStart, initEnd, file, flags, romOffset, romSize;
};

struct SymbolEntry
{
    u32 address, size;
    std::string name;
};

bool reserved = false;
std::vector<u8> image;                          // the variables' first values, from kMain on
std::vector<Overlay> overlays;
std::vector<SymbolEntry> symbols;               // by address
std::unordered_map<std::string, u32> symbolAddress;
u32 entry = 0;
Shared* shared = nullptr;
u32 values[60];                                 // what SetValue was given; the game's memory can be cleared or loaded
const Module* modules = nullptr;
u32 moduleCount = 0;

NDS* console = nullptr;
u64* gameStack = nullptr;                       // PC_gameStack, PC_hostStack, PC_callStack of the game
u64* consoleStack = nullptr;
u64* callStack = nullptr;
u32 hostTable = 0;
u32 constants = 0, constantsEnd = 0;     // the program's, in the game's memory
u32 programSum = 0;                             // of the game's program: a save state is only for the same one
u32 (*eventHandler)(u32, u32, u32, u32) = nullptr;
bool given[60];                                 // which values SetValue was given
#ifdef _WIN32
DWORD gameThread = 0;                           // the thread that runs the game's turn now
#endif
long (*fatal)(void*) = nullptr;
bool started = false, resetWanted = false;
u32 resetParameter = 0;
std::string stopped;
game::Counters counters{};

// ---------------------------------------------------------------- the game's turn

constexpr u32 kCpuBlocked = CPUStop_DMA9 | CPUStop_GXStall;

bool Blocked() { return console->ARM9.Halted || (console->CPUStop & kCpuBlocked); }

void RunGame(ARMv5* cpu)
{
    NDS& nds = cpu->NDS;
    if (!started)
    {
        nds.ARM9Timestamp = nds.ARM9Target;
        return;
    }
    if (cpu->Halted == 1 && !nds.HaltInterrupted(0))
    {
        nds.ARM9Timestamp = nds.ARM9Target;
        return;
    }
    cpu->Halted = 0;
#ifdef _WIN32
    gameThread = GetCurrentThreadId();
#else
    // The signals of this thread have a stack of their own: the game's may be at its end.
    thread_local std::vector<u8> signalStack;
    if (signalStack.empty())
    {
        signalStack.resize(256 << 10);
        stack_t own{};
        own.ss_sp = signalStack.data();
        own.ss_size = signalStack.size();
        sigaltstack(&own, nullptr);
#ifdef __x86_64__
        // The game's code keeps the stack's bounds where Windows has them, at gs. Nothing else uses that here.
        static thread_local u64 bounds[4];
        syscall(SYS_arch_prctl, 0x1001 /* ARCH_SET_GS */, bounds);
#endif
    }
#endif
    while (started && nds.ARM9Timestamp < nds.ARM9Target)
    {
        counters.switches++;
        shared->irq = cpu->IRQ != 0;
        shared->turnOver = 0;
#ifdef __aarch64__
        nsmb_enter(consoleStack, gameStack, game::Base, 0);
#else
        nsmb_enter(consoleStack, gameStack, kStacks, kStacks + kStackSize * kStackCount);
#endif
        if (Blocked()) break;
    }
#ifdef _WIN32
    gameThread = 0;
#endif
    if (cpu->Halted == 1) nds.ARM9Timestamp = std::max(nds.ARM9Timestamp, nds.ARM9Target);
    if (cpu->Halted == 2) cpu->Halted = 0;
    if (!started) nds.ARM9Timestamp = nds.ARM9Target;
}

// After everything that takes time or changes the hardware. True when it is the console's turn: the game gives it back as
// soon as the function that was called returns.
inline bool Spend(u32 cycles)
{
    console->ARM9Timestamp += cycles;
    shared->irq = console->ARM9.IRQ != 0;
    if (console->ARM9Timestamp < console->ARM9Target && !Blocked()) return false;
    shared->turnOver = 1;
    return true;
}

constexpr u32 kAccess = 8;              // cycles of the ARM9 for one access

SYSV u32 Read8(u32 address) { counters.reads++; u32 v = console->ARM9Read8(address); Spend(kAccess); return v; }
SYSV u32 Read16(u32 address) { counters.reads++; u32 v = console->ARM9Read16(address & ~1); Spend(kAccess); return v; }
SYSV u32 Read32(u32 address) { counters.reads++; u32 v = console->ARM9Read32(address & ~3); Spend(kAccess); return v; }
SYSV void Write8(u32 address, u32 value) { counters.writes++; console->ARM9Write8(address, value); Spend(kAccess); }
SYSV void Write16(u32 address, u32 value) { counters.writes++; console->ARM9Write16(address & ~1, value); Spend(kAccess); }
SYSV void Write32(u32 address, u32 value) { counters.writes++; console->ARM9Write32(address & ~3, value); Spend(kAccess); }

bool IsHardware(u32 address) { return address - kHardware < kHardwareEnd - kHardware; }

SYSV u32 Copy(u32 from, u32 to, u32 size, u32 unit)
{
    counters.copies++;
    const bool in = IsHardware(from), out = IsHardware(to);
    u32 i = 0;
    while (i < size)
    {
        u32 value;
        if (unit == 4)
        {
            value = in ? console->ARM9Read32(from + i) : *Ptr<u32>(from + i);
            if (out) console->ARM9Write32(to + i, value);
            else *Ptr<u32>(to + i) = value;
        }
        else
        {
            value = in ? console->ARM9Read16(from + i) : *Ptr<u16>(from + i);
            if (out) console->ARM9Write16(to + i, value);
            else *Ptr<u16>(to + i) = value;
        }
        i += unit;
        if (Blocked()) break;
    }
    Spend(i / 4);
    return i;
}

SYSV u32 Fill(u32 value, u32 to, u32 size, u32 unit)
{
    counters.copies++;
    u32 i = 0;
    while (i < size)
    {
        if (unit == 4) console->ARM9Write32(to + i, value);
        else console->ARM9Write16(to + i, value);
        i += unit;
        if (Blocked()) break;
    }
    Spend(i / 4);
    return i;
}

SYSV u32 Send(u32 from, u32 to, u32 size)
{
    counters.copies++;
    u32 i = 0;
    while (i < size)
    {
        const u32 value = *Ptr<u32>(from + i);
        i += 4;
        if (!IsHardware(to)) *Ptr<u32>(to) = value;
        else
        {
            console->ARM9Write32(to, value);
            if (Spend(2)) break;
        }
    }
    return i;
}

SYSV void Halt()
{
    console->ARM9.Halted = 1;
    shared->turnOver = 1;
}

SYSV void Wait(u32 cycles) { Spend(cycles); }

SYSV void ResetModule(u32 id)
{
    const Module& m = modules[id];
    if (m.dataEnd > m.dataStart) memcpy(Ptr<void>(m.dataStart), &image[m.dataStart - kMain], m.dataEnd - m.dataStart);
    if (m.bssEnd > m.bssStart) memset(Ptr<void>(m.bssStart), 0, m.bssEnd - m.bssStart);
}

SYSV u32 OverlayInfo(u32 id, u32 info)
{
    if (id >= overlays.size()) return 0;
    const Overlay& o = overlays[id];
    u32* out = Ptr<u32>(info);                  // FSOverlayInfo, but for its target
    memcpy(out, &o, 32);
    out[9] = o.romOffset;
    out[10] = o.romSize;
    return 1;
}

void End()
{
    started = false;            // the game gives the turn back and does not get another one
    shared->turnOver = 1;
}

SYSV void WantReset(u32 parameter)
{
    resetWanted = true;
    resetParameter = parameter;
    fprintf(stderr, "game: starts again, parameter %08X\n", parameter);
    End();
}

SYSV void StopGame(u32 text)
{
    const char* const why = Ptr<const char>(text);
    stopped = why;
    fprintf(stderr, "game: stopped: %s\n%s", why, game::Stack(*callStack, 24).c_str());
    fflush(stderr);
    End();
}

SYSV void LogText(u32 text) { fprintf(stderr, "game: says: %s\n", Ptr<const char>(text)); }
SYSV u32 Event(u32 event, u32 a, u32 b, u32 c)
{
    return eventHandler ? eventHandler(event, a, b, c) : 0;
}

// ---------------------------------------------------------------- plain accesses to the hardware
// The volatile accesses and the SDK's copies come through the functions above. What else writes video memory or palettes
// faults here: the page gets what the hardware has, the instruction runs, and what it changed goes to the hardware. (On arm64 the
// instruction's work is done here: Emulated.)

struct Page
{
    u32 address;
    u8 before[4096];
};
Page pages[4];
int pageCount = 0;
std::map<u32, u64> faultPlaces;
bool lenient = false;

bool IsVideo(u32 address) { return address >= 0x05000000 && address < 0x08000000; }

// (SetLenient) in the log, the first few times.
void SayNothingThere(u32 pc, u32 address, bool write)
{
    static int said = 0;
    if (++said > 8) return;
    fprintf(stderr, "game: warning: %s of address %08X at %s: nothing is there (a mod's file is not right)%s\n", write ? "write" : "read", address,
            game::Name(pc).c_str(), said == 8 ? "; not logged again" : "");
}

#ifdef __aarch64__
bool Emulated(arm64::Registers& r, bool write)
{
    const u64 pc = r.pc - game::Base;
    if (!console || pc < kCode || pc >= kCode + kCodeSize) return false;
    u32 code;
    memcpy(&code, (const void*)r.pc, 4);
    u64 at = 0;
    arm64::Registers look = r;
    const bool known = arm64::Access(look, code, [&](u64 a, u8*, unsigned) { at = at ? at : a; }, [&](u64 a, const u8*, unsigned) { at = at ? at : a; });
    if (known && lenient && at - game::Base < 0x100000000ull && !IsVideo((u32)at))
    {
        SayNothingThere((u32)pc, (u32)(at - game::Base), write);
        return arm64::Access(r, code, [](u64, u8* to, unsigned size) { memset(to, 0, size); }, [](u64, const u8*, unsigned) {});
    }
    if (!known || at - game::Base >= 0x100000000ull || !IsVideo((u32)at))
    {
        fprintf(stderr, "game: %s of address %08llX at %s (%08X)\n%s", write ? "write" : "read", (unsigned long long)(at - game::Base),
                game::Name((u32)pc).c_str(), code, game::Stack(r.sp, 24).c_str());
        fflush(stderr);
        return false;
    }
    counters.faults++;
    faultPlaces[(u32)pc]++;
    // By halves, as the hardware takes them, and only what is another value: the same as Stepped does.
    return arm64::Access(r, code,
        [](u64 a, u8* to, unsigned size) {
            for (unsigned i = 0; i < size; i++) to[i] = (u8)(console->ARM9Read16((u32)(a + i) & ~1u) >> ((a + i) & 1) * 8);
        },
        [](u64 a, const u8* from, unsigned size) {
            for (unsigned i = 0; i < size;)
            {
                const u32 half = (u32)(a + i) & ~1u;
                const u16 before = console->ARM9Read16(half);
                u16 now = before;
                for (; i < size && ((u32)(a + i) & ~1u) == half; i++) ((u8*)&now)[(a + i) & 1] = from[i];
                if (now != before) console->ARM9Write16(half, now);
            }
        });
}
#else
// A page of video memory with what the hardware has in it, or nothing that can be read or written.
void OpenPage(u32 address)
{
#ifdef _WIN32
    VirtualAlloc(Ptr<void>(address), 4096, MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    VirtualProtect(Ptr<void>(address), 4096, PAGE_READWRITE, &old);
#else
    mprotect(Ptr<void>(address), 4096, PROT_READ | PROT_WRITE);
#endif
}

void ClosePage(u32 address)
{
#ifdef _WIN32
    DWORD old;
    VirtualProtect(Ptr<void>(address), 4096, PAGE_NOACCESS, &old);
#else
    mprotect(Ptr<void>(address), 4096, PROT_NONE);
#endif
}

// After the instruction: what it changed goes to the hardware.
bool Stepped()
{
    if (pageCount == 0) return false;
    for (int i = 0; i < pageCount; i++)
    {
        Page& p = pages[i];
        const u16* now = Ptr<const u16>(p.address);
        const u16* before = (const u16*)p.before;
        for (u32 n = 0; n < 2048; n++)
            if (now[n] != before[n]) console->ARM9Write16(p.address + n * 2, now[n]);
        ClosePage(p.address);
    }
    pageCount = 0;
    return true;
}

// Empty memory at an address that has none (what is written there stays, which no game looks for). Not in the first 64 KB: no program
// can have memory there.
bool OpenNothing(u32 address)
{
    const u32 block = address & ~0xFFFFu;
    if (block == 0) return false;
#ifdef _WIN32
    if (VirtualAlloc(Ptr<void>(block), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return true;
    // (the hardware's place is taken already, but not used)
    MEMORY_BASIC_INFORMATION is{};
    if (!IsHardware(address) || !VirtualQuery(Ptr<void>(address), &is, sizeof is) || is.State != MEM_RESERVE) return false;
    return VirtualAlloc(Ptr<void>(address & ~4095u), 4096, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
    if (IsHardware(address)) return mprotect(Ptr<void>(address & ~4095u), 4096, PROT_READ | PROT_WRITE) == 0;
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
    void* const at = mmap(Ptr<void>(block), 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (at == MAP_FAILED) return false;
    if (at == Ptr<void>(block)) return true;
    munmap(at, 0x10000);
    return false;
#endif
}

// An access that faulted.
enum class Fault { Ends, Alone, Again };        // Alone: the instruction at pc can run, but only that one (Stepped follows)
Fault Faulted(u64 pc, u64 sp, u64 address, bool write)
{
    if (!console || pc < kCode || pc >= kCode + kCodeSize) return Fault::Ends;
    if (lenient && address < 0x100000000ull && !IsVideo((u32)address) && OpenNothing((u32)address))
    {
        SayNothingThere((u32)pc, (u32)address, write);
        return Fault::Again;
    }
    if (address >= 0x100000000ull || !IsVideo((u32)address) || pageCount == 4)
    {
        fprintf(stderr, "game: %s of address %08llX at %s\n%s", write ? "write" : "read",
                (unsigned long long)address, game::Name((u32)pc).c_str(), game::Stack(sp, 24).c_str());
        fflush(stderr);
        return Fault::Ends;
    }
    counters.faults++;
    faultPlaces[(u32)pc]++;
    Page& p = pages[pageCount++];
    p.address = (u32)address & ~4095u;
    OpenPage(p.address);
    u32* words = Ptr<u32>(p.address);
    for (u32 n = 0; n < 1024; n++) words[n] = console->ARM9Read32(p.address + n * 4);
    memcpy(p.before, words, 4096);
    return Fault::Alone;
}
#endif

#ifdef _WIN32
// What ends the program. In the game's turn Windows does not find the program's own handler through the game's stack.
LONG Fatal(EXCEPTION_POINTERS* info)
{
    switch (info->ExceptionRecord->ExceptionCode)
    {
    case EXCEPTION_ACCESS_VIOLATION: case EXCEPTION_IN_PAGE_ERROR: case EXCEPTION_ILLEGAL_INSTRUCTION: case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW: case EXCEPTION_INT_DIVIDE_BY_ZERO: case EXCEPTION_INT_OVERFLOW:
        if (fatal && gameThread && gameThread == GetCurrentThreadId()) return fatal(info);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI OnException(EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    CONTEXT& context = *info->ContextRecord;
    if (record.ExceptionCode == EXCEPTION_SINGLE_STEP && Stepped())
    {
        context.EFlags &= ~0x100u;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2) return Fatal(info);
    const Fault fault = Faulted(context.Rip, context.Rsp, record.ExceptionInformation[1], record.ExceptionInformation[0] != 0);
    if (fault == Fault::Ends) return Fatal(info);
    if (fault == Fault::Alone) context.EFlags |= 0x100;
    return EXCEPTION_CONTINUE_EXECUTION;
}
#elif defined(__aarch64__)
void OnSignal(int signal, siginfo_t* info, void* context)
{
    if (signal == SIGSEGV || signal == SIGBUS)
    {
        arm64::Registers r{};
        auto* const m = &((ucontext_t*)context)->uc_mcontext;
#ifdef __APPLE__
        auto& s = (*m)->__ss;
        memcpy(r.x, s.__x, sizeof s.__x);
        r.x[29] = s.__fp;
        r.x[30] = s.__lr;
        r.sp = s.__sp;
        r.pc = s.__pc;
        memcpy(r.v, (*m)->__ns.__v, sizeof r.v);
        const bool write = (*m)->__es.__esr & 0x40;
#else
        memcpy(r.x, m->regs, sizeof r.x);
        r.sp = m->sp;
        r.pc = m->pc;
        fpsimd_context* vectors = nullptr;
        bool write = false;
        for (u8* at = (u8*)m->__reserved; at < (u8*)m->__reserved + sizeof m->__reserved;)
        {
            _aarch64_ctx* const head = (_aarch64_ctx*)at;
            if (!head->magic || !head->size) break;
            if (head->magic == FPSIMD_MAGIC) vectors = (fpsimd_context*)at;
            if (head->magic == ESR_MAGIC) write = ((esr_context*)at)->esr & 0x40;
            at += head->size;
        }
        if (vectors) memcpy(r.v, vectors->vregs, sizeof r.v);
#endif
        if (Emulated(r, write))
        {
#ifdef __APPLE__
            memcpy(s.__x, r.x, sizeof s.__x);
            s.__fp = r.x[29];
            s.__lr = r.x[30];
            s.__sp = r.sp;
            s.__pc = r.pc;
            if (r.vChanged) memcpy((*m)->__ns.__v, r.v, sizeof r.v);
#else
            memcpy(m->regs, r.x, sizeof r.x);
            m->sp = r.sp;
            m->pc = r.pc;
            if (r.vChanged && vectors) memcpy(vectors->vregs, r.v, sizeof r.v);
#endif
            return;
        }
    }
    const game::Signal what{ signal, info, context };
    if (fatal) fatal((void*)&what);
    std::signal(signal, SIG_DFL);           // (it comes again, and ends the program)
}
#else
void OnSignal(int signal, siginfo_t* info, void* context)
{
    greg_t* const r = ((ucontext_t*)context)->uc_mcontext.gregs;
    if (signal == SIGTRAP && Stepped())
    {
        r[REG_EFL] &= ~0x100ll;
        return;
    }
    if (signal == SIGSEGV)
        if (const Fault fault = Faulted(r[REG_RIP], r[REG_RSP], (u64)info->si_addr, r[REG_ERR] & 2); fault != Fault::Ends)
        {
            if (fault == Fault::Alone) r[REG_EFL] |= 0x100;
            return;
        }
    const game::Signal what{ signal, info, context };
    if (fatal) fatal((void*)&what);
    std::signal(signal, SIG_DFL);           // (it comes again, and ends the program)
    if (signal == SIGTRAP) raise(signal);
}
#endif

// ---------------------------------------------------------------- the ROM

u32 Get32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }

// Nintendo's compression of programs: from the end to the front.
std::vector<u8> Unpack(const u8* data, size_t size)
{
    std::vector<u8> out(data, data + size);
    if (size < 8) return out;
    const u32 bounds = Get32(data + size - 8), growth = Get32(data + size - 4);
    // (a mod's ROM can have anything there: what does not fit is left as it is)
    if (growth == 0 || growth > 0x400000 || (bounds >> 24) > size || (bounds & 0xFFFFFF) > size) return out;
    out.resize(size + growth);
    size_t from = size - (bounds >> 24), to = size + growth, stop = size - (bounds & 0xFFFFFF);
    while (from > stop)
    {
        u32 bits = data[--from];
        for (int i = 0; i < 8 && from > stop; i++, bits <<= 1)
        {
            if (!(bits & 0x80))
            {
                if (to == 0) return out;
                out[--to] = data[--from];
                continue;
            }
            if (from < stop + 2) return out;
            const u32 high = data[--from], low = data[--from];
            const size_t distance = ((high << 8 | low) & 0xFFF) + 3;
            for (u32 n = (high >> 4) + 3; n > 0; n--)
            {
                if (to == 0 || to - 1 + distance >= out.size()) return out;
                to--;
                out[to] = out[to + distance];
            }
        }
    }
    return out;
}

struct Block { u32 ram; std::vector<u8> data; };

std::vector<u8> ReadOverlay(const u8* rom, const Overlay& o)
{
    if (o.flags & (1 << 24)) return Unpack(rom + o.romOffset, std::min(o.flags & 0xFFFFFF, o.romSize));
    return {rom + o.romOffset, rom + o.romOffset + o.romSize};
}

// like: the ROM that this one was made from (some tools leave out the mark behind the program that tells where its parameters are).
bool ReadRom(const u8* rom, size_t size, std::vector<Block>& blocks, std::vector<Overlay>& overlays, std::string& why, const u8* like = nullptr)
{
    // blocks: the main program, what it copies to the CPU's fast memories and elsewhere, then the overlays.
    if (size < 0x200) { why = "the ROM is too short"; return false; }
    const u32 arm9 = Get32(rom + 0x20), ram = Get32(rom + 0x28), length = Get32(rom + 0x2C);
    const u32 fat = Get32(rom + 0x48), table = Get32(rom + 0x50), tableSize = Get32(rom + 0x54);
    if ((u64)arm9 + length + 12 > size || (u64)table + tableSize > size) { why = "the ROM is not complete"; return false; }
    u32 params = Get32(rom + arm9 + length + 4);
    const bool marked = Get32(rom + arm9 + length) == 0xDEC00621;
    if (!marked && like) params = Get32(like + Get32(like + 0x20) + Get32(like + 0x2C) + 4);
    // (they end with a mark of their own; a tool that lengthens the program, as Newer's was, can leave the one behind it wrong)
    const auto there = [&](u32 at) { return (u64)at + 0x24 <= length && Get32(rom + arm9 + at + 0x1C) == 0xDEC00621 && Get32(rom + arm9 + at + 0x20) == 0x2106C0DE; };
    if (!there(params))
        for (u32 at = 0; at < 0x4000; at += 4)
            if (there(at)) { params = at; break; }
    if ((!marked && !like && !there(params)) || (u64)params + 0x24 > length) { why = "the ROM has no module parameters"; return false; }
    const u32 list = Get32(rom + arm9 + params), listEnd = Get32(rom + arm9 + params + 4), dataAt = Get32(rom + arm9 + params + 8);
    const u32 packedEnd = Get32(rom + arm9 + params + 20);
    Block main{ ram, {} };
    if (packedEnd)
    {
        if (packedEnd < ram || packedEnd - ram > length) { why = "the ROM's program is not complete"; return false; }
        main.data = Unpack(rom + arm9, packedEnd - ram);
        main.data.insert(main.data.end(), rom + arm9 + (packedEnd - ram), rom + arm9 + length);
    }
    else main.data.assign(rom + arm9, rom + arm9 + length);
    blocks.push_back(std::move(main));
    const std::vector<u8> program = blocks[0].data;
    u32 at = dataAt - ram;
    for (u32 p = list - ram; p < listEnd - ram && (u64)p + 12 <= program.size(); p += 12)
    {
        const u32 to = Get32(&program[p]), bytes = Get32(&program[p + 4]);
        if ((u64)at + bytes > program.size()) { why = "the ROM's program is not complete"; return false; }
        blocks.push_back({ to, std::vector<u8>(program.begin() + at, program.begin() + at + bytes) });
        at += bytes;
    }
    overlays.clear();
    for (u32 i = 0; i < tableSize / 32; i++)
    {
        Overlay o{};
        memcpy(&o, rom + table + i * 32, 32);
        if ((u64)fat + (u64)o.file * 8 + 8 > size) { why = "an overlay of the ROM is not complete"; return false; }
        const u32 start = Get32(rom + fat + o.file * 8), end = Get32(rom + fat + o.file * 8 + 4);
        if (end > size || start > end) { why = "an overlay of the ROM is not complete"; return false; }
        o.romOffset = start;
        o.romSize = end - start;
        overlays.push_back(o);
    }
    return true;
}

// ---------------------------------------------------------------- the program

extern "C" const unsigned char nsmb_game_elf[];
extern "C" const unsigned char nsmb_game_elf_end[];
extern "C" const u32 nsmb_game_fits;
extern "C" const unsigned char nsmb_coop_elf[];
extern "C" const unsigned char nsmb_coop_elf_end[];

bool coop = false;              // SetCoop

bool ReadProgram(const std::string& path, std::vector<u8>& out)
{
    if (path.empty())
    {
        if (coop) out.assign(nsmb_coop_elf, nsmb_coop_elf_end);
        else out.assign(nsmb_game_elf, nsmb_game_elf_end);
        return out.size() >= 52;
    }
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    out.resize(ftell(f));
    fseek(f, 0, SEEK_SET);
    const bool ok = fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

#ifdef _WIN32
bool Map(u32 address, u32 size, HANDLE section, u32 offset)
{
    return MapViewOfFileEx(section, FILE_MAP_ALL_ACCESS, 0, offset, size, Ptr<void>(address)) == Ptr<void>(address);
}

bool Take(u32 address, u32 size, DWORD type, DWORD protection)
{
    return VirtualAlloc(Ptr<void>(address), size, type, protection) == Ptr<void>(address);
}
#elif defined(__aarch64__)
// (inside of the 4 GB that Reserve has taken)
bool Map(u32 address, u32 size, int file, u32 offset, int protection = PROT_READ | PROT_WRITE)
{
    void* const at = Ptr<void>(address);
    return mmap(at, size, protection, MAP_FIXED | (file < 0 ? MAP_PRIVATE | MAP_ANON | MAP_NORESERVE : MAP_SHARED), file, offset) == at;
}

// Memory that can be at more than one address.
int SharedMemory(u32 size)
{
#ifdef __ANDROID__
    return ASharedMemory_create("nsmb-main", size);
#elif defined(__APPLE__)
    char name[32];
    snprintf(name, sizeof name, "/replumbed-%d", (int)getpid());
    const int file = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (file < 0) return -1;
    shm_unlink(name);
#else
    const int file = (int)syscall(SYS_memfd_create, "nsmb-main", 1u);
#endif
#ifndef __ANDROID__
    return ftruncate(file, size) == 0 ? file : -1;
#endif
}

// 4 GB at a multiple of 4 GB. The first place is one that the system leaves alone, so that it is the same in every run: a save state has
// addresses of this computer's in it.
#ifdef __APPLE__
constexpr u64 kPlaces[] = { 0x2D000000000, 0x2E000000000, 0x31000000000, 0x35000000000 };
#else
constexpr u64 kPlaces[] = { 0x2D00000000, 0x2E00000000, 0x3100000000, 0x3500000000, 0x1D00000000, 0x4100000000 };
#endif

bool TakePlace()
{
    for (const u64 place : kPlaces)
    {
        void* const got = mmap((void*)place, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
        if (got == (void*)place) { game::Base = place; return true; }
        if (got != MAP_FAILED) munmap(got, 1ull << 32);
    }
    // Anywhere, then.
    void* const got = mmap(nullptr, 2ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (got == MAP_FAILED) return false;
    game::Base = ((u64)got + 0xFFFFFFFF) & ~0xFFFFFFFFull;
    return true;
}
#else
int SharedMemory(u32 size)
{
    const int file = memfd_create("nsmb-main", MFD_CLOEXEC);
    return file >= 0 && ftruncate(file, size) == 0 ? file : -1;
}
bool TakePlace() { return true; }

bool Map(u32 address, u32 size, int file, u32 offset, int protection = PROT_READ | PROT_WRITE)
{
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
    void* const at = Ptr<void>(address);
    void* const got = mmap(at, size, protection, MAP_FIXED_NOREPLACE | (file < 0 ? MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE : MAP_SHARED), file, offset);
    if (got != at && got != MAP_FAILED) munmap(got, size), errno = EEXIST;      // (kernels before 4.17 take it as a wish)
    return got == at;
}
#endif

void ProtectCode(bool write)
{
#ifdef _WIN32
    DWORD old;
    VirtualProtect(Ptr<void>(kCode), kCodeSize, write ? PAGE_READWRITE : PAGE_EXECUTE_READ, &old);
    if (!write) FlushInstructionCache(GetCurrentProcess(), Ptr<void>(kCode), kCodeSize);
#else
    mprotect(Ptr<void>(kCode), kCodeSize, PROT_READ | (write ? PROT_WRITE : PROT_EXEC));
#ifdef __APPLE__
    if (!write) sys_icache_invalidate(Ptr<void>(kCode), kCodeSize);
#elif defined(__aarch64__)
    if (!write) __builtin___clear_cache(Ptr<char>(kCode), Ptr<char>(kCode + kCodeSize));
#endif
#endif
}
}

namespace game
{
#ifdef __aarch64__
u64 Base = 0;
#endif

// The co-op game has its heaps (decomp/src/Nitro/OsInit.cpp) in memory that the DS doesn't have.
static bool TakeMore()
{
    static bool done = false;
    if (done) return true;
#ifdef _WIN32
    UnmapViewOfFile(Ptr<void>(kMore));
    done = Take(kMore, kMoreSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
#ifndef __aarch64__
    munmap(Ptr<void>(kMore), kMoreSize);
#endif
    done = Map(kMore, kMoreSize, -1, 0);
#endif
    return done;
}

bool Reserve(std::string& why)
{
    if (reserved) return true;
#ifdef _WIN32
    HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kMainSize, nullptr);
    const bool ok = section && Take(kItcm, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) && Map(kMain, kMainSize, section, 0)
        && Map(kMore, kMoreSize, section, 0) && Take(kDtcm, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)
        && Map(kShared, 0x10000, section, kMainSize - 0x10000)
        && Take(kHardware, kHardwareEnd - kHardware, MEM_RESERVE, PAGE_NOACCESS)
        && Take(kStacks, kStackRegion, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)
        && Take(kCode, kCodeSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)
        && Take(kBios, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!ok)
    {
        why = "the addresses of the DS's memory are taken (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    AddVectoredExceptionHandler(1, OnException);
#else
    const int file = SharedMemory(kMainSize);
    const bool ok = file >= 0 && TakePlace() && Map(kItcm, 0x10000, -1, 0) && Map(kMain, kMainSize, file, 0)
        && Map(kMore, kMoreSize, file, 0) && Map(kDtcm, 0x10000, -1, 0) && Map(kShared, 0x10000, file, kMainSize - 0x10000)
        && Map(kHardware, kHardwareEnd - kHardware, -1, 0, PROT_NONE) && Map(kStacks, kStackRegion, -1, 0)
        && Map(kCode, kCodeSize, -1, 0) && Map(kBios, 0x10000, -1, 0);
    if (!ok)
    {
        why = "the addresses of the DS's memory are taken (error " + std::to_string(errno) + ")";
        return false;
    }
    close(file);
    struct sigaction action{};
    action.sa_sigaction = OnSignal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, nullptr);
#ifdef __aarch64__
    sigaction(SIGBUS, &action, nullptr);
#else
    sigaction(SIGTRAP, &action, nullptr);
#endif
#endif
    return reserved = true;
}

bool Load(const std::string& path, std::vector<u8>& cartridge, std::string& why, int euLanguage, const u8* like)
try
{
    const u8* rom = cartridge.data();
    const size_t romSize = cartridge.size();
    std::vector<u8> file;
    if (!Reserve(why)) return false;
    if (!ReadProgram(path, file) || file.size() < 52 || memcmp(file.data(), "\x7F" "ELF", 4)) { why = "the game's program is missing"; return false; }
    std::vector<Block> blocks;
    if (!ReadRom(rom, romSize, blocks, overlays, why, like)) return false;

    // (an ELF file of 32 or 64 bits; no number in it is longer than 32)
    const u8* d = file.data();
    const bool wide = d[4] == 2;
#ifdef __aarch64__
    if (d[18] != 183) { why = "the game's program is for another processor"; return false; }
#else
    if (d[18] != 62) { why = "the game's program is for another processor"; return false; }
#endif
    entry = Get32(d + 24);
    const u32 heads = Get32(d + (wide ? 32 : 28)), sections = Get32(d + (wide ? 40 : 32));
    const u8* const counts = d + (wide ? 56 : 44);
    const u16 headCount = counts[0] | counts[1] << 8, sectionCount = counts[4] | counts[5] << 8;
    image.assign(kArena - kMain, 0);
    ProtectCode(true);
    for (u32 i = 0; i < headCount; i++)
    {
        const u8* h = d + heads + i * (wide ? 56 : 32);
        const u32 type = Get32(h), offset = Get32(h + (wide ? 8 : 4)), address = Get32(h + (wide ? 16 : 8)), bytes = Get32(h + (wide ? 32 : 16));
        if (type != 1 || bytes == 0) continue;
        if (address >= kMain && address + bytes <= kArena) memcpy(&image[address - kMain], d + offset, bytes);
        else if (address >= kCode && address + bytes <= kCode + kCodeSize) memcpy(Ptr<void>(address), d + offset, bytes);
        else { why = "the game's program has a part at an unknown address"; return false; }
    }
    ProtectCode(false);

    symbols.clear();
    symbolAddress.clear();
    for (u32 i = 0; i < sectionCount; i++)
    {
        const u32 length = wide ? 64 : 40, place = wide ? 24 : 16, one = wide ? 24 : 16;
        const u8* h = d + sections + i * length;
        if (Get32(h + 4) != 2) continue;
        const u32 strings = Get32(d + sections + Get32(h + (wide ? 40 : 24)) * length + place);
        const u32 start = Get32(h + place), bytes = Get32(h + (wide ? 32 : 20));
        for (u32 at = start; at + one <= start + bytes; at += one)
        {
            const u32 name = Get32(d + at), value = Get32(d + at + (wide ? 8 : 4)), size = Get32(d + at + (wide ? 16 : 8));
            if (!name || !value) continue;
            const char* text = (const char*)d + strings + name;
            if (!strncmp(text, "PC_was", 6) || text[0] == '$') continue;
            if (!strncmp(text, "PC_now", 6)) text += 6;     // (a changed function: its name is the place it had)
            else
            symbolAddress.emplace(text, value);
            symbols.push_back({ value, size, text });
        }
    }
    std::sort(symbols.begin(), symbols.end(), [](const SymbolEntry& a, const SymbolEntry& b) { return a.address < b.address; });

    shared = Ptr<Shared>(Symbol("PC_shared"));
    modules = Ptr<const Module>(Symbol("PC_modules"));
    const u32 countAt = Symbol("PC_moduleCount"), assets = Symbol("PC_assets"), table = Symbol("PC_hostTable");
    gameStack = Ptr<u64>(Symbol("PC_gameStack"));
    consoleStack = Ptr<u64>(Symbol("PC_hostStack"));
    callStack = Ptr<u64>(Symbol("PC_callStack"));
    if (!shared || !modules || !countAt || !assets || !table || !gameStack || !consoleStack || !callStack) { why = "the game's program is not complete"; return false; }
    if (Symbol("_ZN4Coop5countE") && !TakeMore()) { why = "there is no room for the game's memory"; return false; }
    moduleCount = Get32(&image[countAt - kMain]);
    constants = Symbol("PC_rodata");
    constantsEnd = Symbol("PC_rodataEnd");

    const auto* region = asia::Identify(like ? like : rom);
    // The pictures and tables that are only in the ROM.
    for (u32 at = assets - kMain; Get32(&image[at + 8]) != 0; at += 16)
    {
        u32 kind = Get32(&image[at]), place = Get32(&image[at + 4]);
        const u32 size = Get32(&image[at + 8]), to = Get32(&image[at + 12]);
        if (euLanguage >= 0 && !europe::Relocate(kind, place)) continue;
        if (region && !asia::Relocate(*region, kind, place)) continue;
        std::vector<u8> overlay;
        const std::vector<u8>* from = nullptr;
        u32 base = 0;
        if (kind >= 3)
        {
            if (kind - 3 >= overlays.size()) { why = "the ROM has too few overlays"; return false; }
            const Overlay& o = overlays[kind - 3];
            overlay = ReadOverlay(rom, o);
            from = &overlay;
            base = o.ram;
        }
        else
        {
            // The main program, or one of the blocks that it copies.
            for (size_t b = blocks.size(); b-- > 0 && !from;)
                if (place >= blocks[b].ram && place + size <= blocks[b].ram + blocks[b].data.size()) { from = &blocks[b].data; base = blocks[b].ram; }
        }
        if (!from || place < base || place + size > base + from->size()) { why = "a table of the game is not in the ROM"; return false; }
        memcpy(&image[to - kMain], from->data() + (place - base), size);
    }

    const resources::Program program{image, kMain, kWatch + kWatchSize};
    if (region)
    {
        if (blocks.front().ram != kMain) throw std::runtime_error("missing regional ARM9 data");
        asia::Prepare(*region, cartridge, blocks.front().data, program);
        asia::Graphics(*region, program, {overlays.at(9).ram, ReadOverlay(rom, overlays.at(9))},
                       {overlays.at(127).ram, ReadOverlay(rom, overlays.at(127))},
                       {overlays.at(128).ram, ReadOverlay(rom, overlays.at(128))},
                       {overlays.at(130).ram, ReadOverlay(rom, overlays.at(130))});
    }
    else if (euLanguage >= 0)
    {
        const auto archives = std::find_if(blocks.begin(), blocks.end(), [](const Block& b) { return b.ram == europe::kArchiveBase; });
        if (blocks.front().ram != kMain || archives == blocks.end()) { why = "missing European ARM9 data"; return false; }
        if (euLanguage == europe::kGerman) europe::GermanMap(program, ReadOverlay(rom, overlays.at(8)));
        europe::Banners(program, euLanguage, ReadOverlay(rom, overlays.at(127)), ReadOverlay(rom, overlays.at(128)),
                        ReadOverlay(rom, overlays.at(134)));
        europe::MinigameSprites(program, euLanguage, {overlays.at(129).ram, ReadOverlay(rom, overlays.at(129))},
                                {overlays.at(130).ram, ReadOverlay(rom, overlays.at(130))});
        europe::Prepare(cartridge, euLanguage, blocks.front().data, archives->data, program);
    }
    void* const functions[] = { (void*)Read8, (void*)Read16, (void*)Read32, (void*)Write8, (void*)Write16, (void*)Write32, (void*)Copy,
                                (void*)Fill, (void*)Send, (void*)Halt, (void*)Wait, (void*)ResetModule, (void*)OverlayInfo, (void*)WantReset,
                                (void*)StopGame, (void*)LogText, (void*)Event, (void*)nsmb_leave };
    memcpy(&image[table - kMain], functions, sizeof functions);
    hostTable = table;
    programSum = nsmb_game_fits && !coop ? nsmb_game_fits : crc32(0, file.data(), (uInt)file.size());
    return true;
}
catch (const std::exception& error)
{
    why = error.what();
    return false;
}

bool Loaded() { return shared != nullptr; }
bool Plays() { return console != nullptr; }
void SetLenient(bool on) { lenient = on; }

bool SameProgram(const u8* rom, size_t romSize, const u8* other, size_t otherSize, std::string& difference, bool european)
{
    std::vector<Block> a, b;
    std::vector<Overlay> aOver, bOver;
    if (!ReadRom(rom, romSize, a, aOver, difference) || !ReadRom(other, otherSize, b, bOver, difference, rom)) return false;
    // What Load takes from the ROM may be other pictures: they don't count.
    struct Range { u32 kind, start, end; };
    std::vector<Range> tables;
    const auto* region = asia::Identify(rom);
    for (u32 at = Symbol("PC_assets") - kMain; Get32(&image[at + 8]) != 0; at += 16)
    {
        u32 kind = Get32(&image[at]), address = Get32(&image[at + 4]);
        if (european && !europe::Relocate(kind, address)) continue;
        if (region && !asia::Relocate(*region, kind, address)) continue;
        tables.push_back({ kind >= 3 ? kind - 2 : 0, address, address + Get32(&image[at + 8]) });
    }
    // (where the packed part of the main program ends: a tool that unpacks it writes 0 there)
    const u32 arm9 = Get32(rom + 0x20), packed = Get32(rom + 0x28) + Get32(rom + arm9 + Get32(rom + 0x2C) + 4) + 20;
    tables.push_back({ 0, packed, packed + 4 });
    int places = 0;
    const auto compare = [&](u32 kind, u32 ram, const std::vector<u8>& x, const std::vector<u8>& y, const std::string& name) {
        bool last = false;
        for (size_t i = 0; i < std::max(x.size(), y.size()); i++)
        {
            const bool differs = i >= x.size() || i >= y.size() || x[i] != y[i];
            if (differs && !last)
            {
                const u32 at = ram + (u32)i;
                if (std::any_of(tables.begin(), tables.end(), [&](const Range& r) { return r.kind == kind && at >= r.start && at < r.end; })) continue;
                char text[80];
                snprintf(text, sizeof text, "%s at 0x%08X", name.c_str(), at);
                if (!places++) difference = text;
            }
            last = differs;
        }
    };
    if (a.size() != b.size() || aOver.size() != bOver.size()) { difference = "more or fewer parts"; return false; }
    for (size_t i = 0; i < a.size(); i++)
    {
        if (a[i].ram != b[i].ram) { difference = "a part at another address"; return false; }
        compare(0, a[i].ram, a[i].data, b[i].data, "the main program");
    }
    for (size_t i = 0; i < aOver.size(); i++)
    {
        const Overlay &x = aOver[i], &y = bOver[i];
        if (x.ram != y.ram || x.size != y.size || x.bss != y.bss || x.initStart != y.initStart || x.initEnd != y.initEnd)
        {
            difference = "overlay " + std::to_string(i) + "'s place";
            return false;
        }
        compare((u32)i + 1, x.ram, ReadOverlay(rom, x), ReadOverlay(other, y), "overlay " + std::to_string(i));
    }
    if (places > 1) difference += " and " + std::to_string(places - 1) + " more places";
    return places == 0;
}

void Attach(NDS& nds)
{
    console = &nds;
    nds.MainRAM = Ptr<u8>(kMain);
    if (Symbol("_ZN4Coop5countE")) nds.LargerMainRAM = 0x7FFFFF;
    nds.ARM9.NativeRun = RunGame;
}

void Start(u32 parameter)
{
    memcpy(Ptr<void>(kMain), image.data(), image.size());
    memcpy(shared->values, values, sizeof values);
    memset(Ptr<void>(kItcm), 0, 0x10000);
    memset(Ptr<void>(kDtcm), 0, 0x10000);
    for (u32 i = 0; i < 0x1000; i += 4) At<u32>(kBios + i) = console->ARM9Read32(kBios + i);
    At<u32>(0x027FFC20) = parameter;
    // (pc/game's variables stay, but not what the last run had on the screen)
    if (const u32 message = Symbol("PC_message")) At<u32>(message) = 0;
    if (const u32 asking = Symbol("PC_asking")) At<u8>(asking) = 0;
    resetWanted = false;
    stopped.clear();
    // The first switch goes to the program's entry as if it had been called there.
    u64* sp = Ptr<u64>(kStacks + kStackSize - 64);
#ifdef __aarch64__
    sp -= 8;                                    // (what PC_giveBack keeps: x29 and x30 first)
    memset(sp, 0, 64);
    sp[1] = Base + entry;
#else
    *--sp = 0;                                  // where it would return to
    *--sp = entry;
    for (int i = 0; i < 6; i++) *--sp = 0;
#endif
    *gameStack = (u64)sp - Base;
    started = true;
}

bool ResetWanted(u32& parameter)
{
    parameter = resetParameter;
    return resetWanted;
}

const std::string& Stopped() { return stopped; }

u32 Symbol(const std::string& name)
{
    const auto it = symbolAddress.find(name);
    return it == symbolAddress.end() ? 0 : it->second;
}

std::string Name(u32 address)
{
    auto it = std::upper_bound(symbols.begin(), symbols.end(), address, [](u32 a, const SymbolEntry& s) { return a < s.address; });
    char text[600];
    if (it == symbols.begin()) { snprintf(text, sizeof text, "%08X", address); return text; }
    --it;
    snprintf(text, sizeof text, "%s+0x%X", it->name.c_str(), address - it->address);
    return text;
}

std::string Stack(u64 sp, int count)
{
    std::string out;
    if (sp - Base < 0x100000000ull) sp -= Base;
    if (sp < kStacks || sp >= kStacks + kStackSize * kStackCount) return out;
    const u64 end = (sp - kStacks) / kStackSize * kStackSize + kStacks + kStackSize;
    for (u64 at = sp & ~7ull; at < end && count > 0; at += 8)
    {
#ifdef __aarch64__
        const u64 value = *Ptr<u64>(at) - Base;
#else
        const u64 value = *Ptr<u64>(at);
#endif
        if (value < kCode + 8 || value >= kCode + kCodeSize) continue;
        const u8* p = Ptr<const u8>(value);
#ifdef __aarch64__
        const u32 code = Get32(p - 4);
        const bool call = value % 4 == 0 && ((code & 0xFC000000) == 0x94000000 || (code & 0xFFFFFC1F) == 0xD63F0000);
#else
        const bool call = p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0xF8) == 0x50)
            || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10);
#endif
        if (!call) continue;
        out += "game:   " + Name((u32)value) + "\n";
        count--;
    }
    return out;
}

void SetValue(int index, u32 value)
{
    if (index < 0 || index >= 60) return;
    values[index] = value;
    given[index] = true;
    if (started) shared->values[index] = value;
}
const SpriteOwner* SpriteOwners(int engine) { return shared ? shared->sprites[engine & 1] : nullptr; }
u32 GetValue(int index) { return shared && index >= 0 && index < 60 ? shared->values[index] : 0; }
const Counters& GetCounters() { return counters; }

std::string FaultPlaces(int count)
{
    std::vector<std::pair<u64, u32>> list;
    for (const auto& [at, n] : faultPlaces) list.push_back({ n, at });
    std::sort(list.rbegin(), list.rend());
    std::string out;
    for (const auto& [n, at] : list)
    {
        if (count-- <= 0) break;
        out += (out.empty() ? "" : ", ") + Name(at) + " " + std::to_string(n);
    }
    return out;
}

namespace parts
{
bool Read(const uint8_t* rom, size_t size, const uint8_t* like, Program& out, std::string& why)
{
    std::vector<Block> blocks;
    std::vector<Overlay> overlays;
    if (!ReadRom(rom, size, blocks, overlays, why, like)) return false;
    for (Block& b : blocks) out.parts.push_back({ -1, b.ram, std::move(b.data) });
    for (size_t i = 0; i < overlays.size(); i++) out.parts.push_back({ (int)i, overlays[i].ram, ReadOverlay(rom, overlays[i]) });
    return true;
}

void PlayOther(NDS& nds, const std::unordered_map<std::string, uint32_t>& places)
{
    static Shared own;
    own = {};
    shared = &own;
    memcpy(shared->values, values, sizeof values);
    started = true;                             // (SetValue changes them at once)
    symbolAddress = places;
    memset(Ptr<void>(kMain), 0, kMainSize);
    nds.MainRAM = Ptr<u8>(kMain);
}
void Tell(int index, uint32_t value) { shared->values[index] = value; }
SpriteOwner* Owners(int engine) { return shared->sprites[engine & 1]; }
}

void OnFatal(long (*handler)(void*)) { fatal = handler; }
void OnEvent(u32 (*handler)(u32, u32, u32, u32)) { eventHandler = handler; }
u64 CallStack() { return callStack ? *callStack : 0; }

// ---------------------------------------------------------------- save states
// The console's own state has the main memory, and with it the game's variables. The rest: the fast memories and the stacks,
// of which only the pages that hold something.

void SetCoop() { coop = true; }
bool IsCoop() { return coop; }
u32 CoopProgram() { return crc32(0, nsmb_coop_elf, (uInt)(nsmb_coop_elf_end - nsmb_coop_elf)); }

u32 Program()
{
    // (asked for before Load too, for the launcher's list of states)
    if (!programSum) programSum = nsmb_game_fits ? nsmb_game_fits : crc32(0, nsmb_game_elf, (uInt)(nsmb_game_elf_end - nsmb_game_elf));
#ifdef __aarch64__
    // (a state has addresses of this computer's in it: it fits only when the DS's memory is where it was)
    if (Base != kPlaces[0]) return programSum ^ (u32)(Base >> 32);
#endif
    return programSum;
}

constexpr u32 kPage = 4096;
constexpr struct { u32 start, size; } kKept[] = { { kItcm, 0x10000 }, { kDtcm, 0x10000 }, { kStacks, kStackSize * kStackCount }, { kWatch, kWatchSize } };

void SaveState(std::vector<u8>& out)
{
    if (!Plays()) return SaveAdapted(out);
    static const u8 nothing[kPage] = {};
    const size_t countAt = out.size();
    u32 count = 0;
    out.resize(countAt + 8);
    for (const auto& part : kKept)
        for (u32 at = part.start; at < part.start + part.size; at += kPage)
        {
            const u8* page = Ptr<const u8>(at);
            if (!memcmp(page, nothing, kPage)) continue;
            out.insert(out.end(), (const u8*)&at, (const u8*)&at + 4);
            out.insert(out.end(), page, page + kPage);
            count++;
        }
    const u32 head[2] = { started, count };
    memcpy(&out[countAt], head, 8);
}

bool CheckState(const u8* data, size_t size)
{
    if (!Plays()) return AdaptedStateFits(data, size);
    if (size < 8 || Get32(data) != 1 || size != 8 + (u64)Get32(data + 4) * (4 + kPage)) return false;
    for (size_t at = 8; at < size; at += 4 + kPage)
    {
        const u32 address = Get32(data + at);
        bool known = false;
        for (const auto& part : kKept) known |= address >= part.start && address < part.start + part.size && address % kPage == 0;
        if (!known) return false;
    }
    return true;
}

void LoadState(const u8* data, size_t size)
{
    if (!Plays()) return LoadAdapted(data, size);
    for (const auto& part : kKept) memset(Ptr<void>(part.start), 0, part.size);
    for (size_t at = 8; at < size; at += 4 + kPage) memcpy(Ptr<void>(Get32(data + at)), data + at + 4, kPage);
    // The program's own things in the game's memory are those of now, and so are its constants: another version's have the places
    // that its changed functions had.
    u32 other = 0;
    for (u32 at = constants; at < constantsEnd; at++) other += At<u8>(at) != image[at - kMain];
    if (other) fprintf(stderr, "states: %u bytes of the program's constants were another version's\n", other);
    memcpy(Ptr<void>(constants), &image[constants - kMain], constantsEnd - constants);
    memcpy(Ptr<void>(hostTable), &image[hostTable - kMain], 18 * 8);
    for (int i = 0; i < 60; i++)
        if (given[i]) shared->values[i] = values[i];
    started = true;
    resetWanted = false;
    stopped.clear();
}
}
