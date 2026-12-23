#pragma once

#include "Graphics/Model.hpp"

// The shapes the picture closes and opens through, as models with a hole.
class FadeMask {
public:
    enum Shape {
        CIRCLE,
        FADE_CIRCLE,
        BOWSER,
        MARIO,
        LUIGI,
        WARIO,
        YOSHI,
        STAR,
        SLIDE_DOWN,
        SLIDE_UP,
        SHAPE_COUNT
    };

    enum Mode {                     // what the hole is around
        MODE_CENTER = 1
    };

    Model models[SHAPE_COUNT];

    FadeMask();
    virtual ~FadeMask();

    bool loadMaskModels();
    static bool loadMaskModelFile();
    static u8 getCharacterFadeMaskID(u8 character);
};
CHECK_SIZEOF(FadeMask, 0x5A4);
