#pragma once

#include "Math/Random.hpp"
#include "Math/Vec.hpp"
#include "System/Save.hpp"

class Fader;

namespace Game {

extern Fader fader;
extern Fader* activeFader;          // updated every frame
extern u32 localPlayerID;           // 0 without other consoles
extern s32 vsMode;
extern u32 controls;                // OptionSave::Controls
extern Random random;

void setSoundMode(OptionSave::Sound mode);

}
