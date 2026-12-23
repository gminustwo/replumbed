// Where the game is (state.h). Addresses are from New Super Mario Bros. (USA, A2DE).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "state.h"

#include "NDS.h"

namespace nsmb
{
namespace
{
const uint32_t kCurrentScene = 0x0203BD34;   // Scene::currentSceneID (u16)
const uint32_t kActorFreezeFlag = 0x020CA850;   // Stage::actorFreezeFlag (u8; in a level)
const uint32_t kSubSlotsLeft = 0x020876EC;   // OAM::objSlotsLeftSub: 128 when the game drew no sprite on the bottom screen
// WorldmapScene::currentSubscreenState (u8): 0 while the world map's bottom screen shows the
// world, else its options (Sound, Controls) are sliding in, open or sliding out (1-10).
const uint32_t kMapSubscreenState = 0x020CC2C0;
// The title screen's menus on the bottom screen (an object of ov009's, found in memory by its
// vtable): +0x64 the menu (u8), +0x65 its phase (u8; GameState::titleMenu), found by comparing
// memory in the menus (2026-11-28).
const uint32_t kTitleMenuVtable = 0x020DAA94;
const uint32_t kOv009Start = 0x020CC2E0, kOv009End = 0x020DBB80;   // (the overlay's own literals of the vtable)
uint32_t titleMenuAddr = 0;
uint32_t titleMenuScan = 0;

uint32_t Read32(melonDS::NDS& nds, uint32_t addr)
{
    const uint8_t* p = &nds.MainRAM[addr & nds.MainRAMMask];
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

// The title's menu object: kept while it is there, else looked for every few frames.
uint32_t TitleMenu(melonDS::NDS& nds)
{
    if (titleMenuAddr && Read32(nds, titleMenuAddr) == kTitleMenuVtable) return titleMenuAddr;
    titleMenuAddr = 0;
    if (titleMenuScan++ % 8) return 0;
    const uint8_t* ram = nds.MainRAM;
    for (uint32_t off = 0; off + 0x68 <= nds.MainRAMMask + 1; off += 4)
    {
        if (ram[off] != 0x94 || Read32(nds, 0x02000000u + off) != kTitleMenuVtable) continue;
        const uint32_t a = 0x02000000u + off;
        if (a >= kOv009Start && a < kOv009End) continue;
        if (ram[off + 0x64] > 8 || ram[off + 0x65] > 8) continue;
        return titleMenuAddr = a;
    }
    return 0;
}
}

GameState ReadState(melonDS::NDS& nds)
{
    GameState s;
    s.scene = (uint16_t)Read32(nds, kCurrentScene);
    const uint32_t left = Read32(nds, kSubSlotsLeft);
    s.subSprites = left <= 128 ? 128 - (int)left : 0;
    const Scene scene = (Scene)s.scene;
    const bool menuScene = scene == Scene::TitleScreen || scene == Scene::VSMenu || scene == Scene::VSConnect ||
                           scene == Scene::Save || scene == Scene::VSResults || scene == Scene::CorruptedSave ||
                           scene == Scene::SoundTest ||
                           (s.scene >= (uint16_t)Scene::MinigameMenu && s.scene < (uint16_t)Scene::Invalid);
    // (the title scene also plays the intro, on the top screen, with nothing on the bottom one)
    s.bottomMenu = menuScene && s.subSprites > 0;
    if (scene == Scene::TitleScreen)
    {
        if (const uint32_t m = TitleMenu(nds))
        {
            const uint32_t v = Read32(nds, m + 0x64);
            s.titleMenu = (int8_t)(v & 0xFF);
            s.titleMenuPhase = (uint8_t)(v >> 8);
        }
    }
    else titleMenuAddr = 0;
    // The world map's options (from its pause menu) are on the bottom screen only.
    if (scene == Scene::Worldmap && (Read32(nds, kMapSubscreenState) & 0xFF) != 0) s.bottomMenu = true;
    // In a level, the pause menu (on the top screen) freezes the actors with bit 7 of
    // Stage::actorFreezeFlag (found by comparing memory paused and not, 2026-11-27).
    s.paused = scene == Scene::Stage && (Read32(nds, kActorFreezeFlag) & 0x80) != 0;
    s.menu = s.bottomMenu || s.paused || scene == Scene::Worldmap;
    return s;
}

const char* SceneName(uint16_t scene)
{
    switch ((Scene)scene)
    {
    case Scene::Boot: return "starting up";
    case Scene::Connect: return "connecting";
    case Scene::Debug: return "debug";
    case Scene::Stage: return "in a level";
    case Scene::TitleScreen: return "the title screen";
    case Scene::VSMenu: return "the Mario vs. Luigi menu";
    case Scene::VSConnect: return "connecting for Mario vs. Luigi";
    case Scene::Save: return "saving";
    case Scene::World: return "the world";
    case Scene::Worldmap: return "the world map";
    case Scene::VSResults: return "Mario vs. Luigi results";
    case Scene::CorruptedSave: return "a damaged save";
    case Scene::Ending: return "the ending";
    case Scene::StageIntro: return "a level's start card";
    case Scene::GameOver: return "game over";
    case Scene::VSStageIntro: return "a Mario vs. Luigi start card";
    case Scene::SoundTest: return "the sound test";
    case Scene::Key: return "key";
    case Scene::Invalid: return "none yet";
    default:
        return scene >= (uint16_t)Scene::MinigameMenu && scene < (uint16_t)Scene::Invalid ? "the minigames" : "an unknown scene";
    }
}
}
