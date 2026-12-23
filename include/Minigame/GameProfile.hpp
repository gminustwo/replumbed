#pragma once

#include "Entity/Process.hpp"

namespace Minigame {

// The ObjectProfile of a game, with what has to be loaded for it.
struct GameProfile {
    Object* (*constructor)();
    u16 updatePriority;
    u16 renderPriority;
    s32 unk8;                           // 1 or 2; nobody reads it
    s32 musicID;                        // Sound::MusicID
    const u32* archives;                // FS::Archive's, a list
};
CHECK_SIZEOF(GameProfile, 0x14);

inline const GameProfile* getGameProfile(u32 sceneID)
{
    return (const GameProfile*)Game::currentProcessTable[sceneID];
}

}
