// ov054
#include "Actors/PhantomHand.hpp"
#include "Graphics/SpriteList.hpp"

static GXOamAttr phantomHandsTargetPicture11[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16 | SPRITE_256_COLORS, 8, 2)
};

static GXOamAttr phantomHandsTargetPicture9[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16 | SPRITE_256_COLORS, 4, 2)
};

static GXOamAttr phantomHandsTargetPicture10[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16 | SPRITE_256_COLORS, 6, 2)
};

static GXOamAttr phantomHandsTargetPicture8[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16 | SPRITE_256_COLORS, 2, 2)
};

static GXOamAttr phantomHandsTargetPicture7[] = {
    LAST_SPRITE(-7, -9, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture6[] = {
    LAST_SPRITE(-9, -9, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture5[] = {
    LAST_SPRITE(-6, -7, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture4[] = {
    LAST_SPRITE(-7, -8, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture3[] = {
    LAST_SPRITE(-10, -7, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture2[] = {
    LAST_SPRITE(-9, -8, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

static GXOamAttr phantomHandsTargetPicture1[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16 | SPRITE_256_COLORS, 0, 2)
};

GXOamAttr* const PhantomHandsTarget::pictures[11] = {
    phantomHandsTargetPicture1, phantomHandsTargetPicture2, phantomHandsTargetPicture3,
    phantomHandsTargetPicture4, phantomHandsTargetPicture5, phantomHandsTargetPicture6,
    phantomHandsTargetPicture7, phantomHandsTargetPicture8, phantomHandsTargetPicture9,
    phantomHandsTargetPicture10, phantomHandsTargetPicture11
};
