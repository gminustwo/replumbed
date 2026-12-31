// A mod with a program of its own (Newer Super Mario Bros. DS) in one wide screen.
//
// Its program runs on melonDS's emulated CPU, so what Replumbed changes in the game's source (#ifdef NSMB_PC) is not in it. But such a
// program is the original one with parts replaced: most of the functions that matter for the picture are still the game's, at their
// places. Here the emulated CPU stops at those places, and what the source has there for a wide screen is done on its registers and
// memory. The rest of Replumbed (pc/screen, pc/render) reads the game's variables by name (game::Symbol) and gets the DS's addresses.
//
// Which places are the game's is found by comparing the mod with the player's own ROM; a place that the mod changed is left alone, and
// without one of those that a wide picture can't do without, the mod is shown as before, with both of the DS's screens.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace melonDS { class NDS; }

namespace game
{
// After Load. original: the ROM the mod was made from (the US release; others have their places elsewhere). False with the reason: the
// mod can't be played so.
bool Adapt(const uint8_t* original, size_t originalSize, const uint8_t* mod, size_t modSize, std::string& why);
// The mod that the console plays was adapted.
bool Adapted();
// The console's main memory at the DS's address in this process, and the places. Before NDS::Reset and SetupDirectBoot, in place of Attach.
void AttachAdapted(melonDS::NDS& nds);
// Its part of a save state, which SaveState, CheckState and LoadState (game_host.h) ask for: what was going on in a function then.
void SaveAdapted(std::vector<uint8_t>& out);
bool AdaptedStateFits(const uint8_t* data, size_t size);
void LoadAdapted(const uint8_t* data, size_t size);
// Whether the game drew a level's HUD on the lower screen for the picture that was loaded last. (Newer's title is a level without one.)
bool AdaptedHudDrawn();
}
