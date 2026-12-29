// Resource layout of the European cartridge. Used only for the verified A2DP revision 0.
#pragma once

#include "resources.h"

namespace europe
{
using resources::Program;
constexpr uint32_t kArchiveBase = 0x02074E40;

// Translate a PC asset to its European address. False means it is handled separately.
bool Relocate(uint32_t& kind, uint32_t& address);

// Overlay 8 holds a separate world map sprite list for the German sheet.
constexpr int kGerman = 2;
void GermanMap(const Program& program, const std::vector<uint8_t>& overlay);

void MinigameSprites(const Program& program, int language, resources::Overlay buttons, resources::Overlay letters);

void Banners(const Program& program, int language, const std::vector<uint8_t>& tables,
             const std::vector<uint8_t>& graphics, const std::vector<uint8_t>& buttons);

// Reconstruct the archives read from ARM9, then adapt the file table in the in-memory cartridge.
void Prepare(std::vector<uint8_t>& rom, int language, const std::vector<uint8_t>& arm9,
             const std::vector<uint8_t>& archives, const Program& program);
}
