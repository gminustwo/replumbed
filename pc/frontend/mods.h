// Mods of the game itself (levels, music, whole games made from it): patches of its ROM (patch.h) in user/mods. One is played at a time
// (setting game.mod), with a save file and save states of its own.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

#include <string>
#include <vector>

#include "patch.h"

namespace mods
{
// Whether a file's name ends as such a mod's does; or an archive's, which may have one in it; or a save file's.
bool IsMod(const std::string& path);
bool IsSave(const std::string& path);
// Those in the folder, by name.
std::vector<std::string> Find(const std::string& folder);
// The file of one of them ("": it is not there).
std::string FileOf(const std::string& folder, const std::string& name);
// Puts the patch, or all of a .zip's that are for this ROM, into the folder. names: what they are called there. "": added; else why not
// (for the player). A save file of the game, in place of a patch, is not put anywhere: names stays empty and it is in save.
std::string Add(const std::string& path, const std::string& folder, const patch::Bytes& rom, std::vector<std::string>& names, patch::Bytes& save);
}
