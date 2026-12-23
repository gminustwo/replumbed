#pragma once

#include "Types.hpp"

// What the program does apart from the game itself: starting, sleeping, resetting.
namespace App {

enum SleepControl {                 // reasons not to sleep, bits
    USING_WIFI = 2,                 // the screens go dark, the program goes on
    WRITING_SAVE = 0x10,
    PARTIAL_SLEEP_MASK = 0x1F,
    LOADING_STAGE = 0x20,           // nothing happens
    SWITCHING_SCENE = 0x40,
    UNLOADING_STAGE = 0x80,
    DISABLE_SLEEP_MASK = 0xE0
};

enum BootTarget { BOOT_GAME, BOOT_MINIGAMES };

// What reset() passes on to the program that starts then.
#define APP_RESET_PARAM(target, scene, param) ((target) << 16 | (scene) << 8 | (param))

extern u8 sleepControl;

void initBoot();
u32 getBootScene();
void reset(u32 param);

}
