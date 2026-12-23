#pragma once

#include "Minigame/TouchSprite.hpp"

namespace Minigame {

// At the bottom of most menus. It comes up from below when it is shown and goes there when it isn't.
class BackButton : public SlidingSprite {
public:
    Vec2 hiddenPosition;
    Vec2 shownPosition;
    s32 shown;
    u16 picture;                        // MenuSprite

    BackButton();
    virtual ~BackButton();
    virtual void update();
    virtual void draw();

    void setup(s32 x, s32 y, bool enabled, bool shown);     // enabled: false for the gray one
    bool isPressed(s32 console);        // with its sound; it can be pressed only once
    void slide(bool shown);
};
CHECK_SIZEOF(BackButton, 0x60);

// "START Options" at the top of the screen, comes down from above.
class StartOptionsSign : public SlidingSprite {
public:
    Vec2 shownPosition;
    s32 shown;
    u16 picture;                        // MenuSprite
    bool visible;

    StartOptionsSign();
    virtual ~StartOptionsSign();
    virtual void update();
    virtual void draw();

    void setup(s32 x, s32 y, bool visible, bool shown);
    void slideIn();
};
CHECK_SIZEOF(StartOptionsSign, 0x54);

}
