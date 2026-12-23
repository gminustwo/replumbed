#pragma once

#include "Nitro/Snd.hpp"

// The minigames' music and sound effects (ov130), which don't go through SND.
namespace Minigame {
namespace Sound {

extern u8 ready;                        // nothing plays before setup()
extern bool muted;                      // while the console's lid is closed
extern u32 outputEffect;                // NNSSndCaptureOutputEffectType

struct EffectPlayer {                   // what plays longer than a moment
    u8 unk0[8];
    u8 unk8[64][0x14];
};
extern EffectPlayer effectPlayer;

void setup(bool multiBoot);
void update();                          // every frame
void loadGroup(s32 group);
void loadGroup(s32 group, bool unk);
void playSFX(u32 sfxID);
void stopMusic(s32 fadeFrames);
void resetMusic();                      // and its volume
void stopEffects(EffectPlayer* player);
void stopAll();                         // but the player for menus, for good
void mute();
void unmute();

}
}
