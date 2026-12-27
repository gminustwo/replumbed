// Mods of the game itself come as patches of its ROM: xdelta (VCDIFF), BPS, UPS, IPS, PPF, and those that NSMBe exports (.nmp); or as
// the changed ROM. They are applied in memory: the player's ROM stays as it is.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace patch
{
using Bytes = std::vector<uint8_t>;

// Whether it is a ROM of the game's (of any version, changed or not).
bool IsRom(const Bytes& data);
// The ROM with the patch. false: why not (for the player).
bool Apply(const Bytes& rom, const Bytes& file, Bytes& out, std::string& why);
}
