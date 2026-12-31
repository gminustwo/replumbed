// The game as the console's ARM9: the decompiled code, compiled for the PC (tools/pc/build.py), in the place of melonDS's
// interpreter. It runs on its own stacks inside the console's thread and gives the turn back when its time is over.
//
// The DS's memory is at the DS's own addresses in this process, so that the game's pointers are the console's. (On arm64 it can't be: there
// it is at Base, a multiple of 4 GB, and the game's code adds that to every address. See tools/pc/arm64.py.)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace melonDS { class NDS; class ARMv5; }

namespace game
{
// Takes the addresses the game needs. To be called first thing in main(), before anything else gets them.
bool Reserve(std::string& why);
// The program (an ELF file, or the one inside the exe when path is empty) and the ROM its pictures and tables come from.
// Check regional ROMs before loading. Only Europe takes a language index. The host adapts file tables in memory.
bool Load(const std::string& path, std::vector<uint8_t>& rom, std::string& why, int euLanguage = -1,
          const uint8_t* like = nullptr);
bool Loaded();
// The program for co-op (decomp/include/PC/Coop.hpp) in place of the usual one, from the next Load on: before the first one, as
// everything here keeps where the variables are.
void SetCoop();
bool IsCoop();
uint32_t CoopProgram();         // its checksum: only the same ones play together
// The number of the player whose picture it is, among those that the game keeps something for by picture (Types.hpp: PER_PICTURE).
inline uint32_t Picture(uint32_t player) { return IsCoop() ? 0 : player & 1; }
// Whether it is what the console plays (Attach). If not, the ROM is a mod with a program of its own, which runs on the emulated CPU:
// this one's memory is there, but stays empty.
bool Plays();
// For a mod's files: what they have the game read or write where the DS has no memory gives 0 and changes nothing, as it does there,
// in place of ending the program.
void SetLenient(bool on);
// Whether another ROM (a mod's) has the program that the game was compiled from, so that it can be played with Load of that ROM; if not,
// what differs. After Load of the first one.
bool SameProgram(const uint8_t* rom, size_t romSize, const uint8_t* other, size_t otherSize, std::string& difference,
                 bool european = false);

// The console's main memory becomes the game's, and its ARM9 the game. Before NDS::Reset and SetupDirectBoot.
void Attach(melonDS::NDS& nds);
// The start of the program, after NDS::Reset and SetupDirectBoot: its variables as at the start.
void Start(uint32_t resetParameter = 0);
// The game asked for a new start (App::reset) with this parameter: the console has to be reset, then Start.
bool ResetWanted(uint32_t& parameter);
// Why the game stopped for good, or empty.
const std::string& Stopped();

// Where a function or variable of the game is, by its name in the object files; 0 when there is none.
uint32_t Symbol(const std::string& name);
// "_ZN4Game4mainEv+0x12" for an address in the game's code or data.
std::string Name(uint32_t address);
// What the game's stack looks like: the functions whose return addresses are on it.
std::string Stack(uint64_t sp, int count);
#ifdef __aarch64__
extern uint64_t Base;
#else
constexpr uint64_t Base = 0;
#endif
template <class T> T& At(uint32_t address) { return *(T*)(uintptr_t)(Base + address); }
// The game's code: a program counter's address there, or 0.
inline uint32_t CodeAt(uint64_t pc) { return pc - Base >= 0x10000000 && pc - Base < 0x10800000 ? (uint32_t)(pc - Base) : 0; }
template <class T> T& Var(const char* name) { return At<T>(Symbol(name)); }

// A value for the game's PC code (decomp/include/PC/Values.hpp). It is kept when the game starts again.
void SetValue(int index, uint32_t value);
uint32_t GetValue(int index);
// What each of an engine's 128 sprites belongs to, as the game loaded them last (PCSprite of decomp/include/PC/Port.hpp).
struct SpriteOwner
{
    uint32_t owner;
    int16_t x, y;
    uint32_t picture;
};
const SpriteOwner* SpriteOwners(int engine);

// What a save state needs besides the console's own. A state is for the same program only (Program: its checksum).
uint32_t Program();
void SaveState(std::vector<uint8_t>& out);
bool CheckState(const uint8_t* data, size_t size);
void LoadState(const uint8_t* data, size_t size);       // after the console's state was loaded

// The handler for what ends the program while the game has its turn (it gets an EXCEPTION_POINTERS* in Windows, else a Signal*,
// and then those of the whole program), and the game's stack where it called the program last.
#ifndef _WIN32
struct Signal
{
    int number;
    void* info;             // siginfo_t*
    void* context;          // ucontext_t*
};
#endif
void OnFatal(long (*handler)(void*));
// What the game tells the program (PCEvent of decomp/include/PC/Achievements.hpp), on the thread the game runs on.
void OnEvent(uint32_t (*handler)(uint32_t event, uint32_t a, uint32_t b, uint32_t c));
uint64_t CallStack();

struct Counters
{
    uint64_t switches, reads, writes, copies, faults;
};
const Counters& GetCounters();
// The places in the game's code that reach the hardware with plain accesses (slow), the most frequent first.
std::string FaultPlaces(int count);
}
