// What own_game.cpp needs of game_host.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "game_host.h"

namespace game::parts
{
// A ROM's program: the main one with what it copies to the fast memories (-1), and the overlays.
struct Program
{
    struct Part { int overlay; uint32_t ram; std::vector<uint8_t> data; };
    std::vector<Part> parts;
};
bool Read(const uint8_t* rom, size_t size, const uint8_t* like, Program& out, std::string& why);

// The console plays another program than the one that was loaded: its main memory is still at the DS's address here, Symbol answers from
// this table, and SetValue, GetValue and SpriteOwners don't go through its memory.
void PlayOther(melonDS::NDS& nds, const std::unordered_map<std::string, uint32_t>& places);
void Tell(int index, uint32_t value);       // what GetValue gives
SpriteOwner* Owners(int engine);
}
