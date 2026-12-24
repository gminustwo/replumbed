#pragma once

// Other consoles, for Mario vs. Luigi and the minigames for several players: what src/Net/Wifi.cpp asks the program for in place of
// the DS's wireless (pc/net/link.h). Each is an event, PC_EVENT_LINK, with one of these and up to two values or addresses.
enum PCLinkCall {
    PC_LINK_HOST,               // PCLinkGame*: others can join from now on; 0: the network can't be used
    PC_LINK_LOOK,               // the game's number: looks for hosts; 0: the network can't be used
    PC_LINK_HOSTS,              // PCLinkHost[PC_LINK_HOST_COUNT] to fill in: those there are
    PC_LINK_CONNECT,            // which of them; to be called again until it isn't 0: 1 joined, 2 failed
    PC_LINK_CLOSE_ENTRY,        // no one else can join
    PC_LINK_STEP,               // this console's packet, WIFI_CONSOLE_COUNT to fill in: a bit for each that came; 0: not yet
    PC_LINK_END,
    PC_LINK_NUMBER,             // this console's
    PC_LINK_FAILED,             // 1: the others are gone
    PC_LINK_QUALITY             // 0 to 3
};

#define PC_LINK_HOST_COUNT 4
#define PC_LINK_INFO_SIZE 0x70

struct PCLinkGame {
    unsigned int game;          // only the same find each other
    unsigned int most;          // how many can join
    unsigned int size;
    unsigned char info[PC_LINK_INFO_SIZE];
};

struct PCLinkHost {
    unsigned int size;          // of what it tells of itself, 0: there is none
    unsigned char id[8];
    unsigned char info[PC_LINK_INFO_SIZE];
};

// The program (pc/frontend) has this file too, and not what follows.
#ifndef PC_LINK_PROGRAM
struct GXOamAttr;
extern GXOamAttr* PC_headPictures[3];
void PC_setupHeadPictures();
#endif
