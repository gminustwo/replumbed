#pragma once

#include "Types.hpp"

// The connection between the consoles of a multiplayer game.
namespace Net {

enum ConnectionState {
    NET_STOPPED,
    NET_PARENT_MULTIBOOT,
    NET_FAKE_CHILD_SCAN,
    NET_PARENT_BROADCAST,
    NET_CHILD_SCAN,
    NET_SYNCHRONIZING,
    NET_SYNC_TRANSFER,
    NET_FAST_TRANSFER,
    NET_UNUSED,
    NET_ERROR
};

enum ErrorState {                   // bits
    ERROR_TIMEOUT = 0x8000
};

extern u8 connectionState;
extern u16 errorState;

inline bool isActive()
{
    return connectionState != NET_STOPPED && connectionState != NET_ERROR;
}

inline bool isConnected()
{
    return isActive() && connectionState != NET_UNUSED;
}

void stopConnection();
void uploadSignalStrengthPalette(u32 charName, u32 paletteSlot, u8 subScreen);
void renderSignalStrengthIcon(u32 charName, u32 paletteSlot, u8 subScreen);

}
