// Resource layout of the European cartridge. Used only for the verified A2DP revision 0.
#pragma once

#include <cstdint>
#include <vector>

namespace europe
{
// The common archives grow when the language-specific resources are merged. Their contents
// are rebuilt at launch, outside the mutable memory saved in a snapshot.
constexpr uint32_t kArchiveSpace = 0x12000;
constexpr uint32_t kArchiveBase = 0x02074E40;

struct Program
{
    std::vector<uint8_t>& image;
    uint32_t base;
    uint32_t archiveSpace;
};

// Translate a PC asset to its European address. False means it is rebuilt in Prepare instead.
bool Relocate(uint32_t& kind, uint32_t& address);

// Reconstruct the archives read from ARM9, then adapt the file table in the in-memory cartridge.
void Prepare(std::vector<uint8_t>& rom, int language, const std::vector<uint8_t>& arm9,
             const std::vector<uint8_t>& archives, const Program& program);
}
