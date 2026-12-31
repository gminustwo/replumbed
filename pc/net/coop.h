// Co-op for two to four players, each on their own PC, over the link (link.h): the room they gather in, and what the first player's PC
// gives the others at the start. Then the game (pc/game/Coop.cpp) steps the link itself: it runs on every PC and comes to the same
// everywhere, as all begin with the same save file, view and values and are given everyone's buttons in each step.
//
// In the room every PC tells its player's name and character in each of the link's sets, so that who comes later knows them too.
// When the first player starts the game, nobody else can join; the package goes out in pieces, one in each set, and after the set
// with its last piece all begin.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "link.h"

namespace coop
{
constexpr int kPlayers = together::kConsoles;
constexpr int kMark = together::kPacket - 1;    // in a packet: whether it is the game's
constexpr size_t kNameLength = 16;              // bytes
constexpr size_t kCharacterLength = 32;

struct Player
{
    bool there = false;
    std::string name;                           // ("": it gave none)
    std::string character;                      // of its own (user/characters), "": Mario or Luigi
    bool luigi = false;
    bool otherButtons = false;                  // the layout of the DS's buttons (OptionSave::Controls)
    bool ready = false;
};

// What the first player's PC gives the others.
struct Package
{
    uint32_t seed = 0;                          // for the game's random numbers
    int64_t clock = 0;                          // the DS's clock: seconds since 1970, in the first player's own time
    uint32_t viewWidth = 0;                     // of the picture in DS pixels, 20.12
    bool autosave = false;
    std::vector<uint8_t> save;                  // the save file, empty: none
};

enum class Phase
{
    Off,
    Opening,            // the way to the others: the room, or the network
    Looking,            // for a game to join; online: a code is needed first
    Joining,
    Room,
    Starting,           // the package is on its way
    Begins,             // it is there: the game has to be started (Begun)
    Plays,
    Failed              // trouble says why
};
struct View
{
    Phase phase = Phase::Off;
    bool host = false, online = false;
    int me = 0;
    std::array<Player, kPlayers> players;
    int Count() const { int n = 0; for (const Player& p : players) n += p.there; return n; }
    float progress = 0;                         // Starting
    together::OnlineView room;                  // its code
    std::string trouble;
};

// setup: of the link, with the program and what else has to be the same on all PCs.
void Host(const together::Setup& setup, bool online);
void Join(const together::Setup& setup, bool online);
void Leave();                                   // whatever it is at
void Tell(const Player& me);                    // this PC's player
void Start(const Package& package);             // the first player's, in the room
View Now();
// From Begins on: what the game begins with. The link is the game's from then on.
const Package& Begun();
// The game's step: as together::Step.
int Step(uint8_t* packet, uint8_t (*packets)[together::kPacket], uint32_t check);
// The players' names, for the screen and the log ("": Player 2).
std::string NameOf(int player);
}
