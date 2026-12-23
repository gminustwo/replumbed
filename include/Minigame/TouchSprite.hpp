#pragma once

#include "Math/Vec.hpp"

namespace Minigame {

// Something on the lower screen that can be touched. When it is pressed it looks different for a moment.
class TouchSprite {
public:
    enum Trigger {
        NEVER,
        ON_TOUCH,
        ON_ENTER                        // also when the stylus comes from elsewhere
    };

    s16 x;                              // the middle
    s16 y;
    s16 halfWidth;
    s16 halfHeight;
    s32 pressTimer;
    bool pressed;                       // often added to the number of the picture
    bool enabled;
    s32 trigger;
    s32 pressFrames;
    bool touched;                       // the stylus is on it

    TouchSprite();
    virtual ~TouchSprite();
    virtual void update();
    virtual void draw();

    void setup(s32 trigger, s16 x, s16 y, s16 halfWidth, s16 halfHeight);
    bool isTouched(s32 console);        // the trigger, by one of the consoles; < 0: this one
    void press();
    void togglePressed();               // and back after pressFrames
};
CHECK_SIZEOF(TouchSprite, 0x20);

// One that slides over the screen.
class SlidingSprite : public TouchSprite {
public:
    enum Motion { STILL, LINEAR, SMOOTH };

    Vec2 position;                      // while it slides
    Vec2 target;
    fx32 speed;                         // LINEAR: pixels each frame, SMOOTH: at most
    s32 motion;

    SlidingSprite();
    virtual ~SlidingSprite();
    virtual void update();

    void setup(s32 trigger, s16 x, s16 y, s16 halfWidth, s16 halfHeight);
    bool isTouched(s32 console);        // never while it slides
    void slideTo(const Vec2& target, fx32 speed);
    void slideLinearlyTo(const Vec2& target, fx32 speed);
};
CHECK_SIZEOF(SlidingSprite, 0x40);

}
