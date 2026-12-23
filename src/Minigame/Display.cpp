#include "Minigame/Display.hpp"
#include "Nitro/G3d.hpp"

namespace Minigame {

#define DISPCNT_BG0_3D 8

void setSubBG3Offset(s32 x, s32 y)
{
    subBG3X = x;
    subBG3Y = y;
}

void setSubBG2Offset(s32 x, s32 y)
{
    subBG2X = x;
    subBG2Y = y;
}

void setSubBG1Offset(s32 x, s32 y)
{
    subBG1X = x;
    subBG1Y = y;
}

void setSubBG0Offset(s32 x, s32 y)
{
    subBG0X = x;
    subBG0Y = y;
}

void setBG3Offset(s32 x, s32 y)
{
    bg3X = x;
    bg3Y = y;
}

void setBG2Offset(s32 x, s32 y)
{
    bg2X = x;
    bg2Y = y;
}

void setBG1Offset(s32 x, s32 y)
{
    bg1X = x;
    bg1Y = y;
}

void setBG0Offset(s32 x, s32 y)
{
    bg0X = x;
    bg0Y = y;
}

void disable3D()
{
    endFrame3D();
    REG_POWCNT1 &= ~GX_POWER_GEOMETRY;
    REG_POWCNT1 &= ~GX_POWER_RENDER;
    enabled3D = false;
}

void enable3D()
{
    endFrame3D();
    REG_POWCNT1 |= GX_POWER_GEOMETRY;
    REG_POWCNT1 |= GX_POWER_RENDER;
    enabled3D = true;
}

void endFrame3D()
{
    if (!enabled3D)
        return;
    NNS_G3dGeFlushBuffer();
    G3_SwapBuffers(GX_SORTMODE_MANUAL, GX_BUFFERMODE_W);
    swapPending = true;
}

void onVBlank()
{
    if (frameHook != NULL)
        frameHook->onVBlank();
    swapPending = false;
}

void commitFrame()
{
    if (frameHook != NULL && !frameHook->commitFrame())
        return;
    flushSprites();
    loadSprites();
    GX_SetVisiblePlane(visiblePlanes);
    GXS_SetVisiblePlane(visiblePlanesSub);
    if (REG_DISPCNT & DISPCNT_BG0_3D)
        G3X_SetHOffset(bg0X);
    else
        G2_SetBG0Offset(bg0X, bg0Y);
    G2_SetBG1Offset(bg1X, bg1Y);
    G2_SetBG2Offset(bg2X, bg2Y);
    G2_SetBG3Offset(bg3X, bg3Y);
    G2S_SetBG0Offset(subBG0X, subBG0Y);
    G2S_SetBG1Offset(subBG1X, subBG1Y);
    G2S_SetBG2Offset(subBG2X, subBG2Y);
    G2S_SetBG3Offset(subBG3X, subBG3Y);
}

}
