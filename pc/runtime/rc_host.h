// The program's side of the recompiled game code: loading the game library, the
// dispatcher melonDS calls before each ARM9 instruction, and what it counts.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace melonDS { class NDS; class ARMv5; }

namespace rc
{
// Writes rc_layout.h: where this build of melonDS keeps the fields the game library
// reads (tools/recomp.py copies it into the generated code). Returns false on error.
bool WriteLayout(const std::string& path);
uint32_t LayoutHash();

// Loads the game library. romSha1 is the SHA-1 of the ROM being played: a library built
// from another ROM is refused. On failure returns false and sets why.
bool LoadGame(const std::string& path, const std::string& romSha1, std::string& why);
bool Loaded();
// Lets the game library go (before the setup builds it again; no console may be using it).
void UnloadGame();
// Forgets which recompiled code is where in memory (after a save state was loaded: other
// overlays may be in memory now); it is found again as the game runs.
void FlushCode();
// Turns recompiled code on or off for this console (off: the interpreter runs everything).
void Attach(melonDS::NDS& nds, bool enable);
void Reset();

// Code the game ran without recompiled code for it, written so the next build of the
// library includes it (tools/recomp.py --missed).
void SetMissedFile(const std::string& path);
void WriteMissed();

void NewFrame();
// The overlays whose recompiled code ran in the last `frames` frames ("ov010", ...): where the game is.
std::vector<std::string> RecentOverlays(uint32_t frames);
// Recompiled code returns to the dispatcher after every instruction (tests, tracing).
void SetSingleStep(bool on);
struct Stats
{
    uint64_t dispatches = 0;    // chunk entries
    uint64_t interpreted = 0;   // instructions that went to the interpreter
    uint64_t interpretedBios = 0;   // of which in the BIOS
    uint64_t interpretedIrq = 0;    // of which the one before a waiting interrupt
    uint64_t guardFails = 0;    // opcode in memory differed from the recompiled one
    uint64_t stamps = 0, evictions = 0;
};
const Stats& GetStats();
std::string Describe();         // one line: chunks, sections, instructions, generator

// ---------------------------------------------------------------- hooks: game functions in C
// When the game reaches addr (ARM or Thumb) and the words there are `guard` (so the overlay
// that has this function is the one loaded), fn runs in place of the function and the game
// goes on at its return address (fn ends with Return). A pass-through hook runs first and the
// function itself after it (fn may change its arguments). Hooks run with recompiled code on.
using HookFn = void (*)(melonDS::ARMv5* cpu);
struct Hook
{
    uint32_t addr;
    bool thumb;
    std::vector<uint32_t> guard;
    HookFn fn;
    const char* name;
    bool passThrough = false;
};
void AddHook(const Hook& h);
void RemoveHooks();
// A patch point's value (tools/recomp.py PATCH_IMM; the slots are game/patch_values.h's): what
// the recompiled code reads in place of the game's immediate there.
void SetValue(int slot, uint32_t value);
// For hooks: the game's memory as its code sees it, and the return to the caller (at LR).
uint32_t Read32(melonDS::ARMv5* cpu, uint32_t addr);
void Write32(melonDS::ARMv5* cpu, uint32_t addr, uint32_t value);
void Return(melonDS::ARMv5* cpu);
// How often each hook ran since the last call ("name N, ..."), for the log.
std::string TakeHookCounts();
}
