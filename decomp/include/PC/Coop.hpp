#pragma once

// Co-op: up to four players in one picture. This is only in the build of the game that has PC_COOP (tools/pc/build.py --coop);
// the code is in pc/game/Coop.cpp. The game itself keeps to its rules for a single player, and the one that it takes for it (the
// local player) is whoever leads: the picture's own things are about that one.
#include "Math/Vec.hpp"
#include "System/Touch.hpp"

class Base;
class Player;

namespace Coop {

enum Phase {
    PLAYS,
    DYING,                      // the pose and the way out of the picture
    BUBBLE,                     // floats to the others, and is back once it is there
    FOLLOWS,                    // comes out of the entrance after the others; until then it is hidden
    WAITS,                      // has died while another still falls: the course may be lost
    OUT,                        // has no life left: nothing of it until the next course
    SCENE                       // somebody else is in a cutscene, and this one stands by
};

enum {
    LIVES = 5,                  // of a new player, and after all were lost
    KEY_BUBBLE = 0x200          // PAD_BUTTON_L
};

extern s32 count;               // 1 where only one can play, as in a Toad House
extern bool sessionOn;          // of the levels, if not of this one

inline bool active() { return count > 1; }
u8 getPhase(s32 playerID);

// Who is there. A living one plays and is not in a bubble.
bool isLiving(s32 playerID);
s32 countLiving();
bool isLastLiving(const Player& player);                // or none is left
Player* seen(s32 playerID);                             // NULL for one that enemies don't look for; there always is one
Player* inZone(u32 zoneID);                             // of those in a zone the first, or the one that leads
Player* between(fx32 left, fx32 right);
Player* closestTo(const Vec3& position);

// The game runs on each player's PC, and all come to the same as long as they are given the same: in each step of its loop
// every PC gives a packet, and the game goes on with all of them.
void exchange();
u16 getKeys(u32 playerID);
TPData getTouch(u32 playerID);
void getMusicEvents(s32 events[4]);                     // SND::bgmVariables
bool isMusicOver();
bool hasLeft(s32 playerID);                             // its PC is gone
void soundFrom(const Vec3* place);      // before a sound starts: whose it is
bool isLuigiSounding();
bool isPlayedAs(s32 characterID);
u32 ownerOf(const Base& object);         // for PC_setOwner: a player is told by which it is
s32 touchesItem();                                      // who wants the stored item, -1: nobody

void spawnForOthers(u32 itemSettings, const Vec3& place);        // a block opens: what grows a player comes out for each

void beginLevel();                                      // in Game::loadLevel()
void beginArea();                                       // before the players are made
void placePlayers(u8 entranceType);                     // side by side, or one behind the other out of a pipe
bool followsOut(Player& player, u8 spawnType);          // when it is made: true if it has to wait
void update();                                          // in each frame, before the players
void updateCamera();
fx32 pullPicture(fx32 left);                            // how far to move one that begins there, for all to be in it
fx32 getZoom(fx32 zoom);                                // or more, for all to be in the picture
bool keepInPicture(Player& player);                     // true when the edge stopped it
bool fallsOut(const Player& player);                    // into a pit, and not only out of the picture
void setLeader(s32 playerID);

void onDeathBegins(Player& player);
void onDeathOver(Player& player);
void onTravelBegins(Player& player);                    // the picture closes for it
void onTravelMoves(Player& player);                     // and all are there with it
bool isTraveling(const Player& but);                    // somebody else is in a door or a pipe
void enterBubble(Player& player, bool fromAbove);

void onGoal(Player& winner);                            // the others go to the castle behind it
void onSceneBegins(Player& player);
void onSceneEnds();
bool updateTransition(Player& player);                  // Player::coopTransitState()

}
