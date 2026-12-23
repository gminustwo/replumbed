#pragma once

#include "Game/StageEntity3D.hpp"

// Runs the games with cards in Toad Houses: object 0x86.
class Toadsworth : public StageEntity3DAnm {
public:
    enum { CARD_COUNT = 6 };

    typedef bool (Toadsworth::*StateFunction)();

    const StateFunction* updateFunction;
    Vec3 wandPosition;
    fx32 cardX[CARD_COUNT];         // where each card belongs
    fx32 cardY[CARD_COUNT];
    u32 unk500;
    u32 magicEmitter;
    u16 unk508;
    u16 timer;
    u16 unk50C;
    u16 unk50E;
    u16 unk510;
    bool playsSpecialMusic;
    bool leaving;
    u8 cardsShown;                  // a bit for each card that lies open
    bool cardsResolved;             // the game is over: open cards give what they show
    bool unk516;
    bool unk517;
    bool unk518;
    u8 doubled;                     // the card that doubles the others was found
    u8 unk51A;
    u8 unk51B;
    u8 unk51C;
    u8 nextHiddenCard;              // counts up: the one before it goes into its block now
    u8 cardsHidden;                 // a bit for each card that is in its block
    bool unk51F;
    bool unk520;
    bool unk521;
    u8 unk522;
    s8 updateStep;

    virtual ~Toadsworth();
};
CHECK_SIZEOF(Toadsworth, 0x524);
