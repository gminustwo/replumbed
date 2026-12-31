// The mods of the project's own site (github.com/gminustwo/mods), from inside the program: its list, loading one, and which of its files are
// here, so that they can be taken away again. What is loaded is added as any other file is (added.h), by the start screen or the running game.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace store
{
extern const char* const kSite;         // for the browser

enum class State { Not, Loading, Installing, Installed, Old };       // Old: installed, and there is a newer version
struct Mod
{
    std::string id, name, author, kind, version, about;     // kind: "character", "level", "textures"
    uint64_t size = 0;                                      // bytes, of what is loaded
    std::shared_ptr<const std::string> picture;             // a .png (null: not there yet)
    State state = State::Not;
    float progress = 0.0f;                                  // Loading: 0 to 1
    std::vector<std::string> files;                         // Installed, Old: as FilesOf
};
struct View
{
    bool looking = false;               // the list is on its way
    std::string problem;                // why there is none
    std::vector<Mod> mods;              // the newest first
};

// on: the site may be asked. (A test asks only the address in NSMB_MODS_LIST.)
void Start(const std::string& userDir, const std::string& agent, bool on);
void Look();                            // loads the list, unless it is here (on a thread of its own)
View Now();

void Download(const std::string& id);   // one after the other, on a thread of its own
void Stop(const std::string& id);
// One that is loaded and is what the site says it is: it is to be added, and the file goes then. false: none.
struct Loaded { std::string id, file; };
bool Take(Loaded& to);
// "": nothing went wrong since the last time.
std::string Problem();

// The files of one that are here, as "characters/Bolt.nsmbcharacter" in the user folder.
std::vector<std::string> FilesOf(const std::string& id);
void Added(const std::string& id, const std::vector<std::string>& files);       // files empty: it could not be added
void Removed(const std::string& file);
void Finish();                          // at the end of the program: what is being loaded isn't any more
}
