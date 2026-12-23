// Setup: builds the game library from the player's own ROM, on their computer. The first time,
// the build kit (Python and the Zig C compiler) is downloaded into user/recomp-kit, each file
// checked against its SHA-256. Nothing from the game is downloaded or sent anywhere.
#pragma once
#include <functional>
#include <string>

namespace setup
{
struct Progress
{
    // What is happening, and how far (0..1; below 0 when not known).
    std::function<void(const std::string& status, float fraction)> status;
    std::function<bool()> canceled;
};

// Where the recompiler's files are (tools/build_game.py and what it reads): recomp/ beside the
// program in a release, the source tree for a program built and run from it. Empty if missing.
std::string RecompRoot();

// Builds <user>/recomp/nsmb_game.dll (.so) from the ROM. "" when it worked, else why not, in
// words for the player. The build's output goes to <user>/recomp/build.log.
std::string BuildGame(const std::string& rom, const std::string& user, const Progress& progress);
}
