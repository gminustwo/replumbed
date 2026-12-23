#pragma once

#include "Math/Vec.hpp"

namespace Minigame {

// A sprite that slides over the lower screen (ov130).
class SlidingSprite {
public:
    s16 x;
    s16 y;
    u8 unk8[0x34];
    s32 motion;                         // 2: on its way

    SlidingSprite();
    virtual ~SlidingSprite();
    virtual void update();
    virtual void draw();

    void slideTo(const Vec2& position, fx32 speed);
};
CHECK_SIZEOF(SlidingSprite, 0x40);

// One of the players on the screens where they gather: the picture and the name.
class PlayerIcon : public SlidingSprite {
public:
    u16 unk40;
    u8 player;
    u8 unk43;
    bool blinking;
    u8 blinkTimer;
    u8 unk46[2];

    PlayerIcon();
    virtual ~PlayerIcon();
    virtual void update();
    virtual void draw();

    void setup(s32 player);
    void join();                        // to its place among the players there are, with its name
    void markLocalPlayer();             // blinks if that is this console's
};
CHECK_SIZEOF(PlayerIcon, 0x48);

}
