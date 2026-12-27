// The HD graphics from the player's own copy of New Super Mario Bros. U Deluxe or New Super Mario Bros. Wii: the maker (tools/hd, a
// program beside this one) takes what it needs from that game's files and the DS's ROM and makes the packs of user/elements, user/models
// and user/scenes: with both games those of each, from which every part can be chosen. Deluxe's have what only the Wii game has from
// there. The packs of user/sounds, each game's music and sound effects (sounds.h), are made along with them. With a texture pack of the Wii game for the Dolphin emulator, what that has larger is in both.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <string>

namespace hd
{
// What the packs of this version are made by: a new one makes them again.
constexpr int kMaker = 10;
// The packs' names (as in tools/hd/nsmb_hd.py).
constexpr const char *kDeluxeName = "NSMBU Deluxe", *kWiiName = "NSMB Wii";

// The game's files (the folder with Pack, Model, ...) in this folder: that one itself, its "romfs", or where Reluxe keeps them. ""
// if there are none.
std::string GameFiles(const std::string& folder);
// The same for New Super Mario Bros. Wii's (the folder with Object, Stage, ...): that one itself, its "files", "game/files" or "DATA/files".
std::string WiiFiles(const std::string& folder);
// The same for a texture pack of that game for Dolphin (a folder with pictures named tex1_... in it or further down): that one itself or
// its "SMN...", which are the letters that Dolphin knows the game by.
std::string WiiTextures(const std::string& folder);
// A folder near the program's that has them, by one of these three ("": none).
using Finder = std::string (*)(const std::string& folder);
std::string Nearby(const std::string& programDir, Finder files);
// The pack in Dolphin's own folders ("": none).
std::string DolphinsTextures();

bool CanMake(const std::string& programDir);            // the maker is there
// It runs beside the program. What it gets: the program's folder, the ROM, GameFiles' folder and WiiFiles' (one may be "": none),
// WiiTextures' ("": none) and the user folder.
bool Start(const std::string& programDir, const std::string& rom, const std::string& deluxe, const std::string& wii, const std::string& wiiTextures,
           const std::string& userDir);
// Or a character to play as, for the user folder's "characters": from a character's file (.nsmbcharacter, which is only copied), a model
// (.glb, .vrm) or a disc (tools/characters). Only one of the two is made at a time.
bool IsCharacter(const std::string& file);              // by its name
bool StartCharacter(const std::string& programDir, const std::string& rom, const std::string& file, const std::string& userDir);
bool MakesCharacter();                                  // until the next Start
const std::string& Character();                         // the one made: its name
void Stop();
bool Running();
float Progress();                                       // 0 to 1, while it runs
// true once, when it ended by itself. problem: why there are no packs ("": they are ready, for Take).
bool Ended(std::string& problem);
// The new packs take the old ones' place (which nothing may have open).
bool Take(const std::string& userDir);
}
