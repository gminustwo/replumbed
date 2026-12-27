// What a choice of music or sound effects sounds like: while the menu's cursor is on the music, World 1-1's of the version that is chosen
// plays (sounds.h), and on the effects the ticking of its switches, once; on the start screen and while the game waits. It has a sound device
// of its own for that: before the game there is no other one.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

namespace menu_sound
{
// With every picture of the menu. packs: the files to take it from, the first of them that has it; none: it ends. effect: the ticking, not
// the music. own: the DS's, which the packs have too. volume: 0 to 1.
void Update(const std::vector<std::string>& packs, bool effect, bool own, float volume, double now);
// At once: the menu goes, or the packs are made anew.
void Stop();
// (tests) What is heard goes here as well: 16 bits, two channels, 48000 a second.
void WriteTo(FILE* file);
}
