// The link to other consoles for Mario vs. Luigi and the minigames for several players, in place of the DS's wireless: on the
// local network, or online through the gminustwo ports' room service. The game's calls (decomp/src/Net/Wifi.cpp, by way of
// decomp/include/PC/Link.hpp) come in on its own thread; a thread of the link's own does the rest.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "frames.h"

namespace together
{
constexpr int kInfo = 0x70;             // the most that a host tells about itself
constexpr int kHosts = 4;               // that are listed at once

enum class Way { Local, Online };

struct Setup
{
    uint32_t program = 0;               // of the game: both sides need the same
    bool loopback = false;              // tests: only this computer
    int port = 0;                       // tests: in place of the first one, so that several can run at once
    std::string service;                // tests: another room service ("": the ports')
    bool direct = false;                // tests: without its relay
    int lagMs = 0, jitterMs = 0, lossPercent = 0;       // tests: of what this side sends
};
void Begin(const Setup& setup);
// Only those who play the same mod find each other: what it adds to Setup::program.
void SetMod(uint32_t mod);
void Finish();                          // at the program's end

void SetWay(Way way);
Way GetWay();
// Way::Online, for who hosts: others need the room's code, or everybody finds it in the list. Ask: the player says so first
// (OnlineView::AskWho, ChooseRoom). name: the host's, for the list.
enum class Room { Ask, Private, Open };
void SetRoom(Room room, const std::string& name);

// ---- the game's
// (game: a number of its own for each kind, only the same find each other)
bool Host(uint32_t game, const void* info, int size, int most);     // others can join, so many
bool Look(uint32_t game);               // for hosts
struct Found
{
    bool there = false;
    uint8_t id[6] = {};
    int size = 0;
    uint8_t info[kInfo] = {};
};
void Hosts(Found (&found)[kHosts]);
int Connect(int which);                 // called until it says 1: joined, or -1: that failed
void CloseEntry();                      // no one else can join
// This console's packet, and what all had for the set that is due: a bit for each, 0: not there yet, the same packet again.
int Step(const uint8_t* packet, uint8_t (*packets)[kPacket], uint32_t check);
void End();
int Me();
bool Failed();                          // the others are gone
int Quality();                          // 0 to 3

// ---- the program's
struct OpenRoom                         // of a host who lets everybody in
{
    std::string code, name;
    int players = 1, most = 2;
};
struct OnlineView                       // Way::Online, for the screen
{
    enum Phase { Off, AskWho, Opening, Waiting, AskCode, Connecting, Linked, Failed } phase = Off;
    bool host = false;
    bool open = false;                  // the host's room is in the list
    std::string code;                   // the host's room
    std::string trouble;                // why it failed, or the last try did
    // AskCode: the open rooms that can be joined, and how many there are for other versions, games or mods.
    enum List { Asking, Here, NoList } list = Asking;
    std::vector<OpenRoom> rooms;
    int others = 0;
};
OnlineView OnlineNow();
constexpr size_t kCodeLength = 6;
std::string CleanCode(const std::string& typed);        // what of it can be a code's
bool EnterCode(const std::string& typed);               // to join; false: that isn't one
void ChooseRoom(Room room);                             // AskWho's answer

bool Open();                            // as a host, looking, or linked
bool Together();                        // with someone: the game must not stop, nor go back
double Stalled();                       // seconds that the game has been waiting for the others' packets now, 0: it isn't
bool Differs();                         // the games are not the same anymore: they go apart from then on
double Later();                         // seconds that the game's next frame should come later, to stay beside the others
double Waited();                        // seconds that Step() has waited for the others since this was last asked
std::string Line();                     // for the log and the settings: "2 players, 24 ms, ..."; empty: no link
}
