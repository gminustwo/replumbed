// Music and sound effects of New Super Mario Bros. Wii or New Super Mario Bros. U Deluxe in place of the DS's: a pack of user/sounds
// (tools/sounds/make_sounds.py), from the player's own copy of that game. The game's sequences go on in silence for what is in it, and
// tell what plays and where it is (decomp/include/PC/Sounds.hpp); this mixes the recordings into the console's sound.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sounds
{
// The packs in use, one for the music and one for the effects (the same file may be both). "": the DS's. false: why it isn't used.
bool OpenMusic(const std::string& file, std::string& why);
bool OpenEffects(const std::string& file, std::string& why);
// How much is in them: pieces of music, effects.
int MusicCount();
int EffectCount();
// The player's character has a voice of its own (character.h): it is heard then, not the pack's Mario.
void SetOwnVoice(bool own);
// And music of its own, which goes before the pack's and the DS's: a pack that is a part of this file. "": none. false: why it isn't used.
bool OpenOwnMusic(const std::string& file, uint64_t at, uint64_t size, std::string& why);

// What the game asks (PC_EVENT_SOUND). linked: other consoles play along, and enemies have to dance to the same music on all of them.
uint32_t FromGame(uint32_t call, uint32_t a, uint32_t b, bool linked);

// Adds to count samples of the console's sound, two channels each, that were made at this rate. After every frame, on its thread.
void Mix(int16_t* out, int count, double rate);
// What plays ends at once, and what the game says is taken up from there: a state was loaded.
void Reset();
void Close();

// ---- in the menu (menu_sound.h)
// World 1-1's music, or (effect) the ticking of a switch once, from the first of these files that has it, from its start; own: the DS's,
// which the packs have for this. No files: what plays ends. The same again: it goes on.
void Listen(const std::vector<std::string>& files, bool effect, bool own);
// Adds it, as Mix. false: there is nothing.
bool MixMenu(int16_t* out, int count, double rate);
}
