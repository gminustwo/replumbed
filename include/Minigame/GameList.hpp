#pragma once

#include "Types.hpp"

// All games, and what the menus tell the next scenes about the chosen one.
namespace Minigame {

#define GAMES_PER_GENRE 9               // in the menu, in three rows; some places stay empty
#define GAME_COUNT 36                   // of each table

#define NO_RECORD 0xFF
#define SCORE_COUNT 5                   // of each game in the save

// What is saved of a game for one player.
enum RecordKind {
    RECORD_POINTS = 1,                  // the best scores, with a star
    RECORD_COINS = 2,                   // the coins that are left and the highest number so far
    RECORD_COUNT = 3,                   // the best scores, only a number
    RECORD_TIME = 5                     // the best times
};

struct MultiplayerGame {
    u16 sceneID;
    s16 title;                          // messages
    s16 help;
    s16 icon;
    u8 levels;                          // 0: there is one only, otherwise Easy to Difficult, and 1 + what is set at first
};
CHECK_SIZEOF(MultiplayerGame, 0xA);

struct SingleGame {
    u16 sceneID;
    u8 icon;                            // which of the genre's two sets of pictures? unk
    u8 recordID;                        // for Save::readMGScore, or NO_RECORD
    s32 recordKind;
    s32 maxScore;                       // 0: none
    bool32 savesItself;
    s32 defaultScores[SCORE_COUNT];     // in a new save
    s32 unk24;
    s16 title;                          // messages
    s16 help;
};
CHECK_SIZEOF(SingleGame, 0x2C);

}
