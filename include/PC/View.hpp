#pragma once

// The one wide screen that the PC build draws for. The game's code uses these in #ifdef NSMB_PC.
#include "Math/Vec.hpp"
#include "PC/Port.hpp"
#include "PC/Values.hpp"

inline s32 PC_value(u32 index) { return PC_shared.values[index]; }
inline fx32 PC_viewWidth() { return PC_value(PC_VIEW_WIDTH); }

// Where a counter goes that the DS's screen has at x.
inline s32 PC_hudX(s32 x)
{
    s32 extra = PC_value(PC_HUD_EXTRA);
    return x > 160 ? x + extra : x >= 96 ? x + extra / 2 : x;
}

extern "C" fx32 PC_mapCameraMargin(const Vec3* eye, const Vec3* target, fx32 halfFov);
