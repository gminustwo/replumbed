#pragma once

// What the program around the game sets for its PC code (game::SetValue), and what the game tells it. pc/host includes this too.

enum PCValue {
    // The screen's width in DS pixels, fx32: 256 as on the DS, or more.
    PC_VIEW_WIDTH,              // in levels at zoom 1, and what the title screen's 3D has to fill
    PC_MAP_ASPECT,              // of the world map: 4/3 as on the DS, or more
    // Whole pixels.
    PC_SPRITE_LEFT,             // the main screen's sprites are drawn from here ...
    PC_SPRITE_RIGHT,            // ... to here: 0 and 256 on the DS
    PC_SPRITE_LEFT_SUB,         // the same for the lower screen
    PC_SPRITE_RIGHT_SUB,
    PC_HUD_EXTRA,               // how much further right the counters on the right are, and half as much those in the middle
    PC_TEXT_SHIFT,              // how much further right text boxes are
    PC_INTRO_BEYOND,            // how much further the title screen's people go before they are out of sight
    PC_TILE_COLUMNS,            // that are drawn at once of the terrain that is 3D, up to 28
    PC_TEST_WORLD,              // for tests, from 1 on: every level that is loaded is this one
    PC_TEST_LEVEL,
    PC_TEST_AREA,               // 0: the level's first

    // From the game.
    PC_OUT_TITLE_MENU,          // 0x10000 | its step << 8 | the title screen's menu; 0: there is no title screen
    PC_OUT_TITLE_WIDTH,         // fx32: what its 3D camera sees, in pixels of the screen
    PC_OUT_CAMERA_FRAMES,       // how often a level's camera was given its size
    PC_VALUE_COUNT
};
