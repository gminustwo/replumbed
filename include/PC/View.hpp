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

extern "C" {
extern u32 PC_owner;
extern u32 PC_picture;                  // how many the owner has drawn with sprites
extern bool PC_tagHeld;                 // a part of something is drawn that has its tag already
extern u32 PC_hudDrawn;                 // a bit for each PCHudPiece since the sprites were loaded

void PC_setOwner(u32 owner);
void PC_tag3D(u32 owner, u32 part);     // the polygons that come now are this part of it
void PC_tagDirect3D();                  // before an object sends polygons on its own
}

// What is drawn while this exists is a piece of a level's HUD.
class PCHud {
public:
    explicit PCHud(u32 piece) : owner(PC_owner), picture(PC_picture)
    {
        PC_setOwner(PC_OWNER_HUD | piece);
        PC_hudDrawn |= 1 << piece;
    }
    ~PCHud()
    {
        PC_owner = owner;
        PC_picture = picture;
    }

private:
    u32 owner;
    u32 picture;
};

extern "C" fx32 PC_mapCameraMargin(const Vec3* eye, const Vec3* target, fx32 halfFov);

// StageLayout::modelTileMap holds 32 columns, those around the DS's screen: a wide view shows more to one side where the level
// ends on the other. So for each place in it, the tile of the level that is there (0: none); updateModelTiles gets what it needs.
extern u32 PC_modelTilePlaces[0x400];
inline u32 PC_tilePlace(u32 x, u32 y) { return 0x80000000 | (x & 0xFFF0) << 12 | (y & 0xFFF0) >> 4; }

// The map has something to save without asking (PC_AUTOSAVE): it does once the player stands, when all that a level opened is
// open.
extern bool PC_saveDue;
void PC_autosave();
