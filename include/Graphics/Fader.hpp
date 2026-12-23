#pragma once

#include "Graphics/FadeMask.hpp"

// Darkens or brightens both screens between two scenes.
class Fader {
public:
    enum FadingType {
        FADE_ONLY,
        STATIC_MASK,
        FADE_MASK
    };

    enum State {                    // of each player's screens, bits
        FADING_IN = 1,              // cleared at the end
        STARTED_IN = 2,
        START_IN = 4,
        FADING_OUT = 8,
        STARTED_OUT = 0x10,
        START_OUT = 0x20
    };

    enum Target {                   // the screens a player's fade covers, bits
        MAIN_SCREEN = 1,
        SUB_SCREEN = 2
    };

    FadeMask mask;
    s32 targetBrightness;           // 16 for white, -16 for black
    u32 fadingMode;                 // FadeMask::Mode
    fx32 brightnessFactor[2];
    fx32 brightnessIncrement[2];
    u8 fadingTarget[2];
    u8 fadingState[2];
    u8 fadeMaskShape[2];
    u8 fadingType;
    u8 enableDelay;
    u8 unk5C4;
    bool fadingStopped;

    Fader();

    void setupSceneFading(FadingType type, bool fadeBright, bool staticBlend);
    void prepareFadeOut();
    void prepareFadeIn();
    void enableMainScreenFading();
    void disableMainScreenFading();
    void enableSubScreenFading();
    void disableSubScreenFading();

    bool fadeOut(s32 frames);       // for as long as it isn't done, every frame
    bool updateFadeOut(s32 frames, s32 playerID);
    bool updateFadeIn(s32 frames, s32 playerID);
    bool fadedOut();                // one of the players' screens is dark
    bool fadedIn();

    static u32 fadeFrames;          // instead of the length asked for
    static u32 activeFadeMasks;
};
CHECK_SIZEOF(Fader, 0x5C8);
