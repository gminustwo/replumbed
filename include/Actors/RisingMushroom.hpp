#pragma once

#include "Actors/Lift.hpp"
#include "Graphics/Texture.hpp"
#include "Physics/Platform.hpp"

// Object 0xC0, a mushroom that comes out of the ground in the Mega Goomba's room (ov049). Only what others need of it is
// here: its unit isn't written yet.
class RisingMushroom : public LiftBase {
public:
    typedef bool (RisingMushroom::*StateFunction)(s32 arg);

    enum ObjectID { RISING_MUSHROOM_ID = 0xC0 };

    struct Picture {
        Texture texture;
        u8 unk8[0x10];
    };

    RotatingPlatform platforms[3];
    Picture cap;
    Picture stem;
    u32 unk574;
    StateFunction unk578;
    StateFunction updateFunction;
    fx32 height;
    u8 unk58C[0x14];

    bool hiddenState(s32 arg);              // until its event comes
};
CHECK_SIZEOF(RisingMushroom, 0x5A0);
