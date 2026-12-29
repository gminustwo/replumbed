// What the player gives the start screen to add: a patch of the game (mods.h), a save file, a pack or a finished character, a model that a
// character is made from (hd.h); or an archive with any of them, as mods are downloaded.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace added
{
enum class Kind { Patch, Save, Pack, Model, Game };       // Game: New Super Mario Bros. U (hd.h), of which nothing more is taken here
struct File
{
    Kind kind;
    std::string path;
    std::string name;       // its own, in the archive too
    std::string ending;     // a patch's by what is in it (".xdelta", ".nds"), the others' by the name
    std::string folder;     // a pack's, in the user folder ("textures", "characters", ...)
};

// By their names.
bool IsArchive(const std::string& path);
bool IsPack(const std::string& path);

// What there is in the file. An archive is unpacked into the folder `work` (.zip by the program, .7z and .rar by the system's own tool for
// them), which the caller takes away again. "": found; else why not (for the player; it goes on from the file's name if it starts with a
// space or a colon). It takes a while with a large one: stop ends it early.
std::string Open(const std::string& path, const std::string& work, std::vector<File>& files, const std::atomic<bool>& stop);
// The packs among them, copied to where they belong as NAME.new (those in `work` are moved): the caller gives them their names when
// nothing has the old ones open. "": done; else why not.
std::string Place(const std::vector<File>& files, const std::string& work, const std::string& userDir);
}
