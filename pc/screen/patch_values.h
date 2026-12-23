// The slots of the patch points' values (tools/recomp.py PATCH_IMM; rc::SetValue): the
// immediates in the game's code that the program sets. Each must be set to the game's own value
// before the game runs (widescreen.cpp Enable): a slot left at 0 changes the game.
#pragma once

namespace nsmb
{
enum PatchValue
{
    // OAM::draw's helpers drop a sprite at or past this X: 256 on the DS; a wide view's width
    // (at most 448: X 448-511 is the left edge's) so the HUD can be drawn past 256 pixels.
    kSpriteRightEdge = 0,
    // ... and left of this X minus the sprite's width: 0 on the DS (slot 2: half of it).
    kSpriteLeftEdge = 1,
    kSpriteLeftEdgeHalf = 2,
    // The same for the bottom screen's sprites (OAM::drawSub and drawMtxSub): 256, 0, 0.
    kSubSpriteRightEdge = 3,
    kSubSpriteLeftEdge = 4,
    kSubSpriteLeftEdgeHalf = 5,
    // The intro's characters stop left of -this (20.12 fixed point; 0x20000, x -32) and go away
    // right of this (0x120000, x 288).
    kIntroOffstage = 6,
    kIntroExit = 7,
};
}
