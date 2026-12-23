// ov128
#include "Minigame/Games/SortOrSplode.hpp"
#include "Graphics/SpriteList.hpp"
#include "Minigame/Display.hpp"
#include "Minigame/GameFiles.hpp"
#include "Minigame/GamePictures.hpp"
#include "Minigame/Sound.hpp"

namespace Minigame {

#define FILE_ELEVATOR_SCREEN 0xCC00
#define FILE_LIGHT_SCREEN 0xCC01                // the edge of the light on the upper screen,
#define FILE_LOWER_SCREEN 0xCC02
#define FILE_UPPER_SCREEN 0xCC03
#define FILE_SHADOW_SCREEN 0xCC04               // and the darkness before a door opens
#define FILE_BG_TILES 0xCC06
#define FILE_BG_PALETTE 0xCC07
#define FILE_SPRITE_TILES 0xCC0D
#define FILE_SPRITE_PALETTE 0xCC0E

#define NO_TILE 0xB100                          // an empty one of the background's
#define LIGHT_X 256                             // of its part of background 0
#define ELEVATOR_WAY 192
#define ELEVATOR_WAIT 192
#define ELEVATOR_SPEED FX32(3)

static const s32 doorY[SortOrSplode::DOOR_COUNT] = { 80, 80 };
static const s32 doorX[SortOrSplode::DOOR_COUNT] = { 0, 256 };
static const s32 gateY[SortOrSplode::GATE_COUNT] = { 8, 184 };
static const s32 gateX[SortOrSplode::GATE_COUNT] = { 128, 128 };
static const s32 rollerY[SortOrSplode::GATE_COUNT] = { 16, 180 };

static GXOamAttr rightDoor3[] = {
    SPRITE(0, 15, SPRITE_16X32, 23, 3),
    SPRITE(16, 15, SPRITE_8X32, 25, 3),
    SPRITE(0, -25, SPRITE_16X32, 151, 3),
    LAST_SPRITE(16, -25, SPRITE_8X32, 153, 3)
};

static GXOamAttr leftDoor3[] = {
    SPRITE(-16, -25, SPRITE_16X32 | SPRITE_FLIP_H, 151, 3),
    SPRITE(-24, -25, SPRITE_8X32 | SPRITE_FLIP_H, 153, 3),
    SPRITE(-16, 15, SPRITE_16X32 | SPRITE_FLIP_H, 23, 3),
    LAST_SPRITE(-24, 15, SPRITE_8X32 | SPRITE_FLIP_H, 25, 3)
};
