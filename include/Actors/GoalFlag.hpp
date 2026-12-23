#pragma once

#include "Entity/Actor.hpp"
#include "Graphics/Animation.hpp"

// The flag that comes up on the castle at the end of a level, once the player has gone in.
class GoalFlag : public Actor {
public:
    typedef bool (GoalFlag::*StateFunction)(void* arg);

    ModelAnm model;
    StateFunction state;
    StateFunction prevState;
    fx32 height;                    // from its place, which is StageLayout::goalX and goalY
    s8 stateStep;

    static bool spawn();

    static BOOL playerInCastle;
};
CHECK_SIZEOF(GoalFlag, 0x1E0);
