// The level's whole terrain, read from the game's memory (level.cpp), for the renderer to draw
// the terrain from rather than from the DS's 512-pixel BG map (render/level_layer.h).
#pragma once

namespace melonDS { class NDS; }
namespace render { struct LevelLayer; }

namespace nsmb
{
// After a frame in a level: the terrain as the game holds it now. False (and out.bg -1) when it is
// not there to read (not in a level, between areas).
bool ReadLevelLayer(melonDS::NDS& nds, render::LevelLayer& out);

// (tests, --test-level W-L) Every level the game loads is world W's level L instead (1-based), so a
// script that enters 1-1 plays another level. Installs a hook: call after Enable().
void SetTestLevel(int world, int level);
}
