// What a choice of music sounds like: while the menu's cursor is on it, World 1-1's of the version that is chosen plays (sounds.h), on the
// start screen and while the game waits. It has a sound device of its own for that: before the game there is no other one.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

namespace menu_music
{
// With every picture of the menu. packs: the files to take it from, the first of them that has it; none: it ends. own: the DS's music, which
// the packs have too. volume: 0 to 1.
void Update(const std::vector<std::string>& packs, bool own, float volume, double now);
// At once: the menu goes, or the packs are made anew.
void Stop();
// (tests) What is heard goes here as well: 16 bits, two channels, 48000 a second.
void WriteTo(FILE* file);
}
