// Mods of the game itself (levels, music, whole games made from it): patches of its ROM (patch.h) in user/mods. One is played at a time
// (setting game.mod), with a save file and save states of its own.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

#include <string>
#include <vector>

#include "added.h"
#include "patch.h"

namespace mods
{
// Whether a file's name ends as such a mod's does; or an archive's, which may have one in it (added.h); or a save file's.
bool IsMod(const std::string& path);
bool IsSave(const std::string& path);
// Those in the folder, by name.
std::vector<std::string> Find(const std::string& folder);
// The file of one of them ("": it is not there).
std::string FileOf(const std::string& folder, const std::string& name);
// Puts the patches among these files that are for this ROM into the folder. archive: the file they came in, or the patch itself.
// names: what they are called there. "": added; else why not (for the player).
std::string Add(const std::vector<added::File>& files, const std::string& archive, const std::string& folder, const patch::Bytes& rom, std::vector<std::string>& names);
// The game's own part of a save file (an emulator's or a card's can have more behind it).
bool ReadSave(const std::string& path, patch::Bytes& save);

// A patch's kind (".xdelta") by what the file starts with (its name can end as anything: .vcdiff, .delta, .patch), ".nds" for a ROM of
// the game's, ".sav" for a save file of it; nullptr: none of them. 0x4200 bytes are enough.
const char* KindOf(const patch::Bytes& start);
// A name that is a file's on every system.
std::string Clean(const std::string& name);
}
