// The title screen goes straight to the Mario game (title.cpp): the game's own first menu
// (Mario Game, Mario vs. Luigi, Minigames, Options) is never shown.
#pragma once
#include <cstdint>

namespace nsmb
{
struct GameState;

// On or off (off: the game's menus as they are). Off by default for scripted tests.
void SetTitleSkip(bool on);

// Before each game frame (on the game's thread): the keys the game gets, from the player's keys,
// whether the player touches the screen, whether they clicked (a mouse button: any button counts
// on the title), and the state after the last frame. Touches go through only when TitleTouch()
// says so.
uint32_t TitleKeys(const GameState& last, uint32_t playerKeys, bool touching, bool clicked);
bool TitleTouch();

// While the title waits for a button, the window shows the title screen (the top one), not the
// game's menu on the bottom one.
bool TitleHoldsLogo();

// "Press any button" under the logo (any thread): not there, waiting, or a button was just pressed.
enum class TitlePrompt { None, Waiting, Pressed };
TitlePrompt TitlePromptNow();
}
