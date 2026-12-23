#include "Minigame/GameInfo.hpp"
#include "System/App.hpp"

namespace Minigame {

#define GGID_JP 0x103
#define GGID_EU 0x800056
#define GGID_US 0x400151

extern char iconPalettePath[];
extern char iconCharPath[];
extern u16 gameNameJP[];
extern u16 gameName[];
extern u16 gameIntroductionJP[];
extern u16 gameIntroduction[];

char iconCharPath[] = "/ipl/d_2d_new_mario_ncg.bin";
char iconPalettePath[] = "/ipl/d_2d_new_mario_ncl.bin";
MBGameRegistry gameInfoEU = { NULL, gameName, gameIntroduction, iconCharPath, iconPalettePath, GGID_EU, 4, { 0 }, { 0 } };
MBGameRegistry gameInfoJP = { NULL, gameNameJP, gameIntroductionJP, iconCharPath, iconPalettePath, GGID_JP, 4, { 0 }, { 0 } };
MBGameRegistry gameInfoUS = { NULL, gameName, gameIntroduction, iconCharPath, iconPalettePath, GGID_US, 4, { 0 }, { 0 } };

MBGameRegistry* getGameInfo()
{
    switch (App::region) {
    case 'J':
        return &gameInfoJP;
    case 'E':
        return &gameInfoEU;
    case 'U':
    default:
        return &gameInfoUS;
    }
}

u32 getGgid()
{
    switch (App::region) {
    case 'J':
        return GGID_JP;
    case 'E':
        return GGID_EU;
    case 'U':
    default:
        return GGID_US;
    }
}

}
