#include "Game/VBlank.hpp"
#include "Graphics/MenuText.hpp"
#include "Graphics/OAM.hpp"
#include "Net/Net.hpp"
#include "Sound/SND.hpp"
#include "System/App.hpp"

#define SIGNAL_ICON_X 2
#define SIGNAL_ICON_Y 174


namespace Net {

extern GXOamAttr signalStrengthSprite[1];
extern char iconPalettePath[];
extern char iconCharPath[];
extern u16 gameNameJP[];
extern u16 gameNameEU[];
extern u16 gameNameUS[];
extern u16 gameIntroductionJP[];
extern u16 gameIntroductionEU[];
extern u16 gameIntroductionUS[];

char iconPalettePath[] = "/ipl/d_2d_new_mario_ncl.bin";
char iconCharPath[] = "/ipl/d_2d_new_mario_ncg.bin";
MBGameRegistry gameInfoEU = {
    NULL, gameNameEU, gameIntroductionEU, iconCharPath, iconPalettePath, NET_GGID_EU, 2, { 0 }, { 0 }
};
MBGameRegistry gameInfoJP = {
    NULL, gameNameJP, gameIntroductionJP, iconCharPath, iconPalettePath, NET_GGID_JP, 2, { 0 }, { 0 }
};
MBGameRegistry gameInfoUS = {
    NULL, gameNameUS, gameIntroductionUS, iconCharPath, iconPalettePath, NET_GGID_US, 2, { 0 }, { 0 }
};

void onPacketPollingDefault()
{
    Game::waitVBlank();
    SND::loop();
}

void onRenderSignalStrengthDefault(u32 charName, u32 paletteSlot)
{
    signalStrengthSprite[0].attr2 = charName | paletteSlot << 12;
    OAM::drawSub(signalStrengthSprite, SIGNAL_ICON_X, SIGNAL_ICON_Y, OAM::PRIORITY_1, 0, 0, NULL, 0, NULL,
                 OAM::SETTINGS_NONE);
}

bool checkMultiBootGgid()
{
    u32 ggid = getMultiBootGgid();
    return ggid == NET_GGID_JP || ggid == NET_GGID_US || ggid == NET_GGID_EU;
}

BOOL startMultiBootParent(u8 character)
{
    ggid = getLocalizedGgid();
    MBGameRegistry* gameInfo = getLocalizedGameInfo();
    ((MultiBootUserParam*)gameInfo->userParam)->character = character;
    return startMultiBootParent(gameInfo);
}

BOOL startChildScan()
{
    ggid = getLocalizedGgid();
    return Core::startChildScan();
}

BOOL startParentBroadcast()
{
    ggid = getLocalizedGgid();
    return Core::startParentBroadcast();
}

void setDefaultHandlers()
{
    setHandlers(onPacketPollingDefault, StopScreen::showConnectionError, onRenderSignalStrengthDefault);
}

MBGameRegistry* getLocalizedGameInfo()
{
    switch (App::region) {
    case 'J':
        return &gameInfoJP;
    case 'E':
        return &gameInfoEU;
    default:
        return &gameInfoUS;
    }
}

u32 getLocalizedGgid()
{
    switch (App::region) {
    case 'J':
        return NET_GGID_JP;
    case 'E':
        return NET_GGID_EU;
    default:
        return NET_GGID_US;
    }
}

}
