// The HD graphics from the player's own copy of New Super Mario Bros. U Deluxe: the maker (tools/hd, a program beside this one)
// takes what it needs from that game's files and the DS's ROM and makes the packs of user/elements, user/models and user/scenes.
// With the files of New Super Mario Bros. Wii too, what only that game has is from there.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <string>

namespace hd
{
// What the packs of this version are made by: a new one makes them again.
constexpr int kMaker = 6;

// The game's files (the folder with Pack, Model, ...) in this folder: that one itself, its "romfs", or where Reluxe keeps them. ""
// if there are none.
std::string GameFiles(const std::string& folder);
// The same for New Super Mario Bros. Wii's (the folder with Object, Stage, ...): that one itself, its "files", "game/files" or "DATA/files".
std::string WiiFiles(const std::string& folder);
// A folder near the program's that has them ("": none).
std::string Nearby(const std::string& programDir, bool wii = false);

bool CanMake(const std::string& programDir);            // the maker is there
// It runs beside the program. What it gets: the program's folder, the ROM, GameFiles' folder, WiiFiles' ("": none) and the user folder.
bool Start(const std::string& programDir, const std::string& rom, const std::string& files, const std::string& wii, const std::string& userDir);
void Stop();
bool Running();
float Progress();                                       // 0 to 1, while it runs
// true once, when it ended by itself. problem: why there are no packs ("": they are ready, for Take).
bool Ended(std::string& problem);
// The new packs take the old ones' place (which nothing may have open).
bool Take(const std::string& userDir);
}
