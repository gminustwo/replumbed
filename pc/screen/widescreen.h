// Widescreen: the game's view made wider than the DS's 256 pixels (widescreen.cpp).
#pragma once

namespace melonDS { class NDS; }

namespace nsmb
{
struct GameState;

// The widest view for now: sprites at X 448-511 count as left of the screen (OAM's X has 9 bits),
// and the level's BG maps are 512 pixels wide. 21:9 at the DS's 192 lines.
constexpr float kMaxViewWidth = 448.0f;

// Installs the game's widescreen hooks (at start, before the game runs; off: the game as it is).
void Enable(bool on);
// (tests) The 3D terrain list in strips of 28 columns when the view needs more (on, the default),
// or as the game has it (off: its further columns run into the next row); columns: narrower
// strips (a test that every strip is drawn in its place).
void SetTileStrips(bool on, int columns = 28);
// The width of the game's view in DS pixels, at the DS's 192 lines: 256 is the DS's own (4:3),
// 341.3 is 16:9, 448 is 21:9. Any thread; it takes effect in the next game frame.
void SetViewWidth(float px);
float ViewWidth();
// After each game frame (on the game's thread): what the wide view needs in the game's memory
// (the HUD placed for the wider screen, the world map's projection), and the frame's widths.
void AfterFrame(melonDS::NDS& nds, const GameState& gs);
// The width the last frame shows: the view width in a level (but for its pause menu) and on the
// world map, else 256.
float FrameViewWidth();
// The width the game's camera had in the last frame (its 3D squeezed from it into 256 pixels).
float FrameGameWidth();
// How far right the last frame's 2D picture is moved, in DS pixels: on the title screen, its
// 256-pixel picture in the middle of the wide screen (0 elsewhere).
float FrameShift();
}
