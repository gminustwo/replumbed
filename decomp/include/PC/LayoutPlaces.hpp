#pragma once

// Where the program around the game (pc/screen/level.cpp) finds what it reads inside a StageLayout, in bytes. The build for co-op has
// one picture where the other one has two, so that everything behind the first of them is somewhere else there. pc/game/View.cpp checks
// these numbers against the class in each of the two builds.
#define PC_LAYOUT_PLACES(place) \
    place(chunkMap, 0x64) place(wrapMask, 0x470) place(viewIDs, 0x478) place(foregrounds, 0x4AC) \
    place(backgroundWaves, 0x638) place(backgroundDrift, 0x678) place(loops, 0x7824) place(turnOffset, 0xA8E8)
#define PC_LAYOUT_PLACES_COOP(place) \
    place(chunkMap, 0x60) place(wrapMask, 0x46C) place(viewIDs, 0x474) place(foregrounds, 0x490) \
    place(backgroundWaves, 0x5A0) place(backgroundDrift, 0x5C0) place(loops, 0x74EC) place(turnOffset, 0xA57C)
