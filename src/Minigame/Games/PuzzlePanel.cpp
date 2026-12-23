// ov128
#include "Minigame/Games/PuzzlePanel.hpp"
#include "Graphics/SpriteList.hpp"
#include "Minigame/Banner.hpp"
#include "Minigame/GamePictures.hpp"
#include "Minigame/Program.hpp"
#include "Minigame/Sound.hpp"
#include "Nitro/Mi.hpp"
#include "System/App.hpp"
#include "System/FS.hpp"
#include "System/Touch.hpp"

namespace Minigame {

#define FILE_PANEL_LOWER_SCREEN 0xDE00
#define FILE_PANEL_BG_TILES 0xDE01
#define FILE_PANEL_BG_PALETTE 0xDE02
#define FILE_PANEL_UPPER_SCREEN 0xDE03
#define FILE_PANEL_SPRITE_PALETTE 0xDE04
#define FILE_SURPRISED_SPHINX_SCREEN 0xDE05
#define FILE_SPHINX_SCREEN 0xDE06
#define FILE_PANEL_SPRITE_TILES 0xDE07

#define PANEL_BG_TILES_OFFSET 0x4000
#define PANEL_BG_PALETTE_OFFSET 0x1A0
#define EMPTY_TILE 0xF361                   // in the backgrounds with the sphinxes

#define MAX_HEARTS 3
#define NO_PANEL 0xFF
#define NO_TOUCHES_LEFT 0xFF

#define PANEL_RADIUS 16
#define FULL_TURN_FRAMES 5
#define BLINK_FRAMES 64
#define SCREEN_BOTTOM 192

#define LEVEL_COUNT 30                      // after them random ones
#define GOAL_COUNT 17
#define FIRST_GOAL_5 4                      // the first with 5 x 5 panels
#define FIRST_GOAL_6 9
#define NO_GOAL 0xFF

#define SHAKE_FRAMES 60
#define SURPRISE_FRAMES 32

static GXOamAttr panelDust0[] = {
    SPRITE(5, -11, SPRITE_8X8, 121, 2),
    SPRITE(-12, -12, SPRITE_16X16, 25, 2),
    SPRITE(4, -12, SPRITE_8X16, 27, 2),
    SPRITE(-12, 4, SPRITE_16X8, 89, 2),
    SPRITE(4, 4, SPRITE_8X8, 91, 2),
    SPRITE(-19, -17, SPRITE_16X16, 122, 2),
    SPRITE(-18, 3, SPRITE_16X16, 186, 2),
    LAST_SPRITE(2, 1, SPRITE_16X16, 186, 2)
};

static GXOamAttr panelDust1[] = {
    SPRITE(-19, -18, SPRITE_16X16, 186, 2),
    SPRITE(-16, 3, SPRITE_8X8, 121, 2),
    SPRITE(9, 1, SPRITE_8X8, 153, 2),
    SPRITE(-8, -8, SPRITE_16X16, 122, 2),
    LAST_SPRITE(5, -18, SPRITE_16X16 | SPRITE_FLIP_H | SPRITE_FLIP_V, 186, 2)
};

static GXOamAttr panelDust2[] = {
    SPRITE(9, -17, SPRITE_8X8, 185, 2),
    SPRITE(-19, -4, SPRITE_8X8, 185, 2),
    SPRITE(-12, -15, SPRITE_8X8, 121, 2),
    SPRITE(8, -1, SPRITE_8X8, 185, 2),
    LAST_SPRITE(-8, -8, SPRITE_16X16, 186, 2)
};

static GXOamAttr panelDust3[] = {
    SPRITE(-16, -18, SPRITE_8X8, 185, 2),
    LAST_SPRITE(-4, -4, SPRITE_8X8, 121, 2)
};

static GXOamAttr panelDust4[] = {
    SPRITE(-15, -14, SPRITE_16X16, 186, 2),
    SPRITE(-11, -13, SPRITE_16X16, 25, 2),
    SPRITE(5, -13, SPRITE_8X16, 27, 2),
    SPRITE(-11, 3, SPRITE_16X8, 89, 2),
    LAST_SPRITE(5, 3, SPRITE_8X8, 91, 2)
};

static GXOamAttr panelDust5[] = {
    SPRITE(5, -11, SPRITE_8X8, 121, 2),
    SPRITE(-8, -8, SPRITE_16X16, 122, 2),
    LAST_SPRITE(-11, -11, SPRITE_8X8, 153, 2)
};

static GXOamAttr* panelDustPictures[6] = {
    panelDust0, panelDust1, panelDust2, panelDust3, panelDust4, panelDust5
};

static GXOamAttr hearts0[] = {
    LAST_SPRITE(-16, -32, SPRITE_32X64 | SPRITE_FLIP_H, 28, 0)
};

static GXOamAttr hearts1[] = {
    SPRITE(-7, -31, SPRITE_16X16, 22, 0),
    LAST_SPRITE(-16, -32, SPRITE_32X64 | SPRITE_FLIP_H, 28, 0)
};

static GXOamAttr hearts2[] = {
    SPRITE(-7, -16, SPRITE_16X16, 22, 0),
    SPRITE(-7, -31, SPRITE_16X16, 22, 0),
    LAST_SPRITE(-16, -32, SPRITE_32X64 | SPRITE_FLIP_H, 28, 0)
};

static GXOamAttr hearts3[] = {
    SPRITE(-7, -1, SPRITE_16X16, 22, 0),
    SPRITE(-7, -16, SPRITE_16X16, 22, 0),
    SPRITE(-7, -31, SPRITE_16X16, 22, 0),
    LAST_SPRITE(-16, -32, SPRITE_32X64 | SPRITE_FLIP_H, 28, 0)
};

// The sphinx thinks of the hearts that are left.
static GXOamAttr* heartsPictures[4] = {
    hearts0, hearts1, hearts2, hearts3
};

static GXOamAttr pointerSprites[] = {
    LAST_SPRITE(-8, -8, SPRITE_16X16, 136, 0)
};

static GXOamAttr* pointerPicture = pointerSprites;

static u8 goal0[16] = {
    0, 0, 0, 0,
    0, 1, 1, 0,
    0, 1, 1, 0,
    0, 0, 0, 0
};

static u8 goal1[16] = {
    1, 0, 0, 1,
    1, 1, 0, 1,
    1, 0, 1, 1,
    1, 0, 0, 1
};

static u8 goal2[16] = {
    1, 0, 0, 1,
    0, 1, 1, 0,
    0, 1, 1, 0,
    1, 0, 0, 1
};

static u8 goal3[16];

static u8 goal4[25] = {
    0, 0, 0, 0, 0,
    0, 1, 1, 1, 0,
    0, 1, 1, 1, 0,
    0, 1, 1, 1, 0,
    0, 0, 0, 0, 0
};

static u8 goal5[25] = {
    1, 0, 0, 0, 1,
    1, 1, 0, 0, 1,
    1, 0, 1, 0, 1,
    1, 0, 0, 1, 1,
    1, 0, 0, 0, 1
};

static u8 goal6[25] = {
    0, 1, 0, 1, 0,
    1, 0, 1, 0, 1,
    0, 1, 0, 1, 0,
    1, 0, 1, 0, 1,
    0, 1, 0, 1, 0
};

static u8 goal7[25];

static u8 goal8[25] = {
    1, 1, 1, 1, 1,
    1, 0, 0, 0, 1,
    1, 1, 1, 1, 1,
    1, 0, 0, 0, 1,
    1, 1, 1, 1, 1
};

static u8 goal9[36] = {
    0, 0, 0, 0, 0, 0,
    0, 1, 1, 1, 1, 0,
    0, 1, 1, 1, 1, 0,
    0, 1, 1, 1, 1, 0,
    0, 1, 1, 1, 1, 0,
    0, 0, 0, 0, 0, 0
};

static u8 goal10[36] = {
    1, 0, 0, 0, 0, 1,
    1, 1, 0, 0, 0, 1,
    1, 0, 1, 0, 0, 1,
    1, 0, 0, 1, 0, 1,
    1, 0, 0, 0, 1, 1,
    1, 0, 0, 0, 0, 1
};

static u8 goal11[36] = {
    0, 1, 0, 1, 0, 1,
    1, 0, 1, 0, 1, 0,
    0, 1, 0, 1, 0, 1,
    1, 0, 1, 0, 1, 0,
    0, 1, 0, 1, 0, 1,
    1, 0, 1, 0, 1, 0
};

static u8 goal12[36] = {
    0, 0, 0, 0, 0, 0,
    0, 0, 1, 1, 0, 0,
    0, 1, 1, 1, 1, 0,
    0, 1, 1, 1, 1, 0,
    0, 0, 1, 1, 0, 0,
    0, 0, 0, 0, 0, 0
};

static u8 goal13[36] = {
    0, 0, 0, 0, 0, 0,
    0, 0, 1, 1, 0, 0,
    0, 1, 0, 0, 1, 0,
    0, 1, 1, 1, 1, 0,
    0, 1, 0, 0, 1, 0,
    0, 1, 0, 0, 1, 0
};

static u8 goal14[36] = {
    1, 1, 1, 1, 1, 1,
    0, 0, 0, 0, 0, 1,
    1, 1, 1, 1, 0, 1,
    1, 0, 1, 1, 0, 1,
    1, 0, 0, 0, 0, 1,
    1, 1, 1, 1, 1, 1
};

static u8 goal15[36] = {
    0, 0, 0, 0, 0, 0,
    1, 1, 0, 0, 1, 1,
    1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1,
    0, 1, 1, 1, 1, 0,
    0, 0, 1, 1, 0, 0
};

static u8 goal16[36] = {
    0, 0, 1, 1, 0, 0,
    0, 1, 1, 1, 1, 0,
    1, 1, 1, 1, 1, 1,
    0, 0, 1, 1, 0, 0,
    0, 0, 1, 1, 0, 0,
    0, 0, 1, 1, 0, 0
};

static u8* goals[] = {
    goal0, goal1, goal2, goal3,
    goal4, goal5, goal6, goal7, goal8,
    goal9, goal10, goal11, goal12, goal13, goal14, goal15, goal16
};

static u16 panelsX4[16] = {
    80, 112, 144, 176,
    80, 112, 144, 176,
    80, 112, 144, 176,
    80, 112, 144, 176
};

static u16 panelsX5[25] = {
    64, 96, 128, 160, 192,
    64, 96, 128, 160, 192,
    64, 96, 128, 160, 192,
    64, 96, 128, 160, 192,
    64, 96, 128, 160, 192
};

static u16 panelsX6[36] = {
    48, 80, 112, 144, 176, 208,
    48, 80, 112, 144, 176, 208,
    48, 80, 112, 144, 176, 208,
    48, 80, 112, 144, 176, 208,
    48, 80, 112, 144, 176, 208,
    48, 80, 112, 144, 176, 208
};

static u16 panelsY4[16] = {
    48, 48, 48, 48,
    80, 80, 80, 80,
    112, 112, 112, 112,
    144, 144, 144, 144
};

static u16 panelsY5[25] = {
    32, 32, 32, 32, 32,
    64, 64, 64, 64, 64,
    96, 96, 96, 96, 96,
    128, 128, 128, 128, 128,
    160, 160, 160, 160, 160
};

static u16 panelsY6[36] = {
    16, 16, 16, 16, 16, 16,
    48, 48, 48, 48, 48, 48,
    80, 80, 80, 80, 80, 80,
    112, 112, 112, 112, 112, 112,
    144, 144, 144, 144, 144, 144,
    176, 176, 176, 176, 176, 176
};

// By size, from 4.
static u16* panelsX[] = { panelsX4, panelsX5, panelsX6 };
static u16* panelsY[] = { panelsY4, panelsY5, panelsY6 };

// The pictures of a panel that turns to the front and to the back.
static u8 turningPictures[2][FULL_TURN_FRAMES] = { { 3, 4, 5, 1, 0 }, { 0, 1, 2, 4, 3 } };

// Whether a level has a goal of its own, 0: that of the level before. 1 and 2 make no difference.
static u8 newGoals[LEVEL_COUNT] = {
    1, 0, 1, 0, 1, 2, 0, 2, 0, 2, 1, 0, 1, 0, 0, 2, 0, 0, 2, 0, 1, 0, 0, 2, 0, 2, 0, 0, 2, 0
};

static u8 levelTurns[LEVEL_COUNT] = {
    1, 1, 1, 2, 2, 1, 1, 1, 2, 2, 1, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3
};

static u8 levelSizes[LEVEL_COUNT] = {
    4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6
};

static const s32 surpriseHops[] = { 2, -2, 2, -2, 2 };
static const s32 surpriseSmallHops[] = { 1, -1, 1, -1, 1 };

static u32 puzzlePanelArchives[] = { FS::Archive::ARCHIVE_PAZZLE_PANEL, FS::Archive::ARCHIVE_END };

GameProfile puzzlePanelProfile = {
    PuzzlePanel::create, SCENE_PUZZLE_PANEL, SCENE_PUZZLE_PANEL, GameScene::MUSIC_GOES_ON, Sound::BGM_PANEL,
    puzzlePanelArchives
};

const PuzzlePanel::PanelFunction PuzzlePanel::surpriseFunctions[] = {
    &PuzzlePanel::updateNoSurprise, &PuzzlePanel::updateSurpriseHop, &PuzzlePanel::updateSurpriseHopAgain
};

// Both sides, three pictures each: full, turned half, turned to the edge.
static const GXOamAttr* panelPictures[] = {
    panelFrontPictures[0], panelFrontPictures[1], panelFrontPictures[2],
    panelBackPictures[0], panelBackPictures[1], panelBackPictures[2]
};

const PuzzlePanel::StateFunction PuzzlePanel::pointerFunctions[] = {
    &PuzzlePanel::updatePointerUp, &PuzzlePanel::updatePointerDown, &PuzzlePanel::updatePointerStill
};

const PuzzlePanel::PanelFunction PuzzlePanel::panelFunctions[] = {
    &PuzzlePanel::updatePanelStill, &PuzzlePanel::updatePanelTurn, &PuzzlePanel::updatePanelBlink,
    &PuzzlePanel::updatePanelFall
};

const PuzzlePanel::StateFunction PuzzlePanel::solutionFunctions[] = {
    &PuzzlePanel::waitForTouch, &PuzzlePanel::turnAll, &PuzzlePanel::turnToStart, &PuzzlePanel::turnSolution
};

const PuzzlePanel::StateFunction PuzzlePanel::signFunctions[] = {
    &PuzzlePanel::updateSignStart, &PuzzlePanel::updateSignComeIn, &PuzzlePanel::updateSignWait,
    &PuzzlePanel::updateSignLeave, &PuzzlePanel::updateSignInCorner
};

const PuzzlePanel::StateFunction PuzzlePanel::phaseFunctions[] = {
    &PuzzlePanel::updateStart, &PuzzlePanel::updateShowGoal, &PuzzlePanel::updatePlay,
    &PuzzlePanel::updateShowMistakes, &PuzzlePanel::updateTakeBack, &PuzzlePanel::updateShowSolution,
    &PuzzlePanel::updateFinish, &PuzzlePanel::updateGameOver
};

PuzzlePanel::~PuzzlePanel()
{
}

// ---------------------------------------------------------------- the sphinxes

void PuzzlePanel::drawDust()
{
    for (s32 i = 0; i < MAX_PANEL_DUST; i++) {
        if (dust[i].visible)
            drawPictureOnBoth(panelDustPictures[dust[i].picture], dust[i].x >> 12, dust[i].y >> 12,
                              OWN_PALETTE, OWN_PRIORITY);
    }
}

void PuzzlePanel::updateDust()
{
    for (s32 i = 0; i < MAX_PANEL_DUST; i++) {
        Dust& cloud = dust[i];
        if (!cloud.active)
            continue;
        if (!cloud.still) {
            cloud.x += cloud.speedX;
            cloud.y += cloud.speedY;
            cloud.speedY -= 0x300;
            if (cloud.speedX > 0)
                cloud.speedX += 0xC00;
            else
                cloud.speedX -= 0xC00;
        }
        cloud.timer++;
        if (cloud.timer >= 4) {
            cloud.frame++;
            if (cloud.frame >= 5) {
                cloud.active = false;
                cloud.visible = false;
            }
        }
    }
}

void PuzzlePanel::addDust(fx32 x, fx32 y, s32 still)
{
    for (s32 i = 0; i < MAX_PANEL_DUST; i++) {
        Dust& cloud = dust[i];
        if (cloud.active)
            continue;
        cloud.active = true;
        cloud.visible = true;
        cloud.timer = 0;
        cloud.picture = 0;
        cloud.frame = 0;
        cloud.still = still;
        cloud.speedX = 0;
        cloud.speedY = 0;
        cloud.x = x;
        cloud.y = y;
        if (still)
            cloud.unk16 = 0;
        else
            cloud.unk16 = getRandomBelow(2);
        if (x >= FX32(128))                 // away from the edge of the screen
            cloud.speedX = -0x100;
        else
            cloud.speedX = 0x100;
        return;
    }
}

void PuzzlePanel::clearDust()
{
    for (s32 i = 0; i < MAX_PANEL_DUST; i++) {
        dust[i].active = false;
        dust[i].visible = false;
    }
}

// They shake for a second, then they fly up through both screens.
void PuzzlePanel::updateSphinxes()
{
    if (!sphinxesFlying) {
        sphinxTimer++;
        sphinxX = (sphinxTimer >> 1 & 1) ? FX32(2) : -FX32(2);
        if (dustDelay != 0) {
            dustDelay--;
        } else {
            s32 x = getRandomBelow(7) * 5;
            s32 y = getRandomBelow(16) + 176;
            addDust(FX32(x), FX32(y), false);
            x = 256 - getRandomBelow(7) * 5;
            y = getRandomBelow(16) + 176;
            addDust(FX32(x), FX32(y), false);
            dustDelay = 3;
        }
        if (sphinxTimer >= SHAKE_FRAMES) {
            sphinxesFlying++;
            sphinxTimer = 0;
            dustDelay = 0;
            sphinxX = 0;
            sphinxSpeed = FX32(1);
        }
    } else if (sphinxY < FX32(512)) {
        sphinxY += sphinxSpeed;
        sphinxSpeed += FX32(0.125);
        if (sphinxY >= FX32(512))
            sphinxY = FX32(512);
        if (dustDelay != 0) {
            dustDelay--;
        } else {
            // Below them. Between the screens the number stays one of pixels.
            s32 y = sphinxY >> 12;
            if (y >= 0 && y <= SCREEN_BOTTOM)
                y = FX32(SCREEN_BOTTOM - y);
            else if (y >= 256)
                y = FX32(-32 - (y - 256));
            addDust(getRandomBelow(7) * FX32(5), y, true);
            addDust(FX32(256 - getRandomBelow(7) * 5), y, true);
            dustDelay = 2;
        }
    }
    s32 x = sphinxX >> 12;
    s32 y = sphinxY >> 12;
    setBG2Offset(x, y);
    if (y >= 256)
        y = 256;
    setSubBG2Offset(x, y);
}

void PuzzlePanel::startSphinxes()
{
    sphinxesActive = true;
    sphinxX = 0;
    sphinxY = 0;
    unk255C = 0;
    sphinxSpeed = 0;
    sphinxTimer = 0;
    dustDelay = 0;
    sphinxesFlying = false;
    Sound::playGameSFX(Sound::SFX_MGS_PNLYOSI2);
}

void PuzzlePanel::resetSphinxes()
{
    sphinxesActive = false;
    setBG2Offset(0, 0);
    setSubBG2Offset(0, 0);
}

void PuzzlePanel::startSurprise()
{
    if (surprises[0].state != SURPRISE_NONE)
        return;
    surprises[0].state = SURPRISE_HOP;
    surprises[0].timer = 0;
    visiblePlanesSub |= GX_PLANE_BG0;
}

void PuzzlePanel::updateSurpriseHopAgain(s32 index)
{
    surprises[index].timer++;
    if (surprises[index].timer >= SURPRISE_FRAMES) {
        surprises[index].timer = 0;
        surprises[index].state = SURPRISE_NONE;
        setSubBG0Offset(0, 0);
        visiblePlanesSub &= ~GX_PLANE_BG0;
        Sound::playSFX(Sound::SFX_MGM_HERU_HEART);
        hearts--;
        return;
    }
    surprises[index].y = surpriseSmallHops[surprises[index].timer >> 3];
    if (surprises[index].timer == 1 || surprises[index].timer == 17)
        Sound::playGameSFX(Sound::SFX_MGS_PNLYOSI);
    setSubBG0Offset(0, surprises[index].y);
}

void PuzzlePanel::updateSurpriseHop(s32 index)
{
    surprises[index].timer++;
    if (surprises[index].timer >= SURPRISE_FRAMES) {
        surprises[index].timer = 0;
        surprises[index].state = SURPRISE_HOP_AGAIN;
        return;
    }
    surprises[index].y = surpriseHops[surprises[index].timer >> 3];
    if (surprises[index].timer == 1 || surprises[index].timer == 17)
        Sound::playGameSFX(Sound::SFX_MGS_PNLYOSI);
    setSubBG0Offset(0, surprises[index].y);
}

void PuzzlePanel::updateNoSurprise(s32 index)
{
}

void PuzzlePanel::updateSurprise()
{
    if (surprises[0].active)
        (this->*surpriseFunctions[surprises[0].state])(0);
}

void PuzzlePanel::showSurprise()
{
    surprises[0].active = true;
    surprises[0].unk0 = 0;
    surprises[0].y = 0;
    surprises[0].timer = 0;
    surprises[0].state = SURPRISE_NONE;
}

void PuzzlePanel::hideSurprise()
{
    surprises[0].active = false;
}

// ---------------------------------------------------------------- the pointer of the solution

void PuzzlePanel::drawPointer()
{
    if (pointerVisible)
        drawSpriteOnLower(pointerPicture, pointerX >> 12, pointerY >> 12, NULL);
}

void PuzzlePanel::updatePointerStill()
{
}

void PuzzlePanel::updatePointerDown()
{
    pointerStepTimer++;
    if (pointerStepTimer < 8)
        return;
    pointerStepTimer = 0;
    pointerY += FX32(4);
    pointerState = 2;
}

void PuzzlePanel::updatePointerUp()
{
    pointerStepTimer++;
    if (pointerStepTimer < 4)
        return;
    pointerStepTimer = 0;
    pointerY -= FX32(4);
    pointerState = 1;
}

void PuzzlePanel::updatePointer()
{
    if (!pointerActive)
        return;
    pointerTimer--;
    if (pointerTimer <= 0) {
        pointerTimer = 0;
        pointerActive = false;
        pointerVisible = false;
        return;
    }
    (this->*pointerFunctions[pointerState])();
}

void PuzzlePanel::startPointer(s32 panel)
{
    pointerActive = true;
    pointerVisible = true;
    pointerX = panelX[panel];
    pointerY = panelY[panel] + FX32(8);
    pointerTimer = 48;
    pointerStepTimer = 0;
    pointerState = 0;
}

// ---------------------------------------------------------------- the hearts and the turns that are left

void PuzzlePanel::drawHearts()
{
    if (heartsVisible)
        drawPictureOnLower(heartsPictures[hearts], 240, 36, OWN_PALETTE, OWN_PRIORITY);
}

void PuzzlePanel::drawSign()
{
    if (!signVisible)
        return;
    if (signState != SIGN_IN_CORNER) {
        s32 x = signX >> 12;
        s32 y = signY >> 12;
        drawNumber(x, y, solutionLength, ON_BOTH, OWN_PRIORITY, CENTERED, YELLOW_DIGITS);
        s32 one = true;
        if (solutionLength >= 2)
            one = false;
        drawPictureOnBoth(turnsPictures[one], x + 44, y, OWN_PALETTE, OWN_PRIORITY);
        return;
    }
    drawPictureOnLower(turnCountPictures[turnsLeft], signX >> 12, signY >> 12, OWN_PALETTE, OWN_PRIORITY);
}

void PuzzlePanel::resetTurnsLeft()
{
    turnsLeft = solutionLength;
}

void PuzzlePanel::countTurn()
{
    if (turnsLeft != 0)
        turnsLeft--;
}

void PuzzlePanel::hideSign()
{
    signVisible = false;
}

void PuzzlePanel::showSign()
{
    signVisible = true;
}

void PuzzlePanel::updateSignInCorner()
{
}

void PuzzlePanel::updateSignLeave()
{
    signX += signSpeed;
    signSpeed -= FX32(0.25);
    if ((signX >> 12) > -64)
        return;
    signDone++;
    signState = SIGN_IN_CORNER;
    signX = FX32(16);
    signY = FX32(36);
    removeBanners(Banner::ALL_KINDS);
    showPauseHint();
    heartsVisible = true;
    turnsLeft = solutionLength;
    signTimer = 0;
    showPanels();
    Sound::playGameSFX(Sound::SFX_MGS_PNLBACK);
}

void PuzzlePanel::updateSignWait()
{
    if (signTimer != 0) {
        signTimer--;
        if (signTimer < 0)
            signTimer = 0;
        return;
    }
    signSpeed = -FX32(3);
    signState = SIGN_LEAVE;
}

void PuzzlePanel::updateSignComeIn()
{
    signX += signSpeed;
    signSpeed -= FX32(0.25);
    s32 x = 88;
    if (App::region == 'U')
        x = 100;
    if ((signX >> 12) > x)
        return;
    signX = FX32(x);
    signState = SIGN_WAIT;
    signTimer = 128;
}

void PuzzlePanel::updateSignStart()
{
    signX = FX32(272);
    signY = FX32(96);
    signSpeed = -FX32(3);
    signVisible = true;
    signState = SIGN_COME_IN;
}

void PuzzlePanel::updateSign()
{
    if (signActive)
        (this->*signFunctions[signState])();
}

void PuzzlePanel::startSign()
{
    signActive = true;
    signState = SIGN_START;
    turnsLeft = 0;
}

// ---------------------------------------------------------------- the panels

inline PuzzlePanel::Area PuzzlePanel::getArea(s32 panel) const
{
    s32 column = panel % size;
    s32 row = panel / size;
    Area area;
    area.width = column == 0 || column == size - 1 ? 2 : 3;
    area.height = row == 0 || row == size - 1 ? 2 : 3;
    area.left = column - 1 < 0 ? 0 : column - 1;
    area.top = row - 1 < 0 ? 0 : row - 1;
    return area;
}

// The panel itself has to wait too until the caller changes turnDelays.
inline void PuzzlePanel::turnAround(s32 panel, bool fast)
{
    Area area = getArea(panel);
    for (s32 y = 0; y < area.height; y++) {
        for (s32 x = 0; x < area.width; x++) {
            s32 i = size * (area.top + y) + area.left + x;
            panelStates[i] = PANEL_TURN;
            panelSides[i] ^= 1;
            turnDelays[i] = 8;
            if (fast)
                panelsDone[i] = true;
        }
    }
}

inline void PuzzlePanel::updatePanels()
{
    for (s32 i = 0; i < panelCount; i++)
        (this->*panelFunctions[panelStates[i]])(i);
}

inline bool PuzzlePanel::isTurning() const
{
    s32 count = 0;
    for (s32 i = 0; i < panelCount; i++) {
        if (panelStates[i] != PANEL_STILL) {
            count++;
            break;
        }
    }
    return count != 0;
}

inline bool PuzzlePanel::isGoalReached() const
{
    s32 count = 0;
    for (s32 i = 0; i < panelCount; i++) {
        if (panelSides[i] != goalSides[i]) {
            count++;
            break;
        }
    }
    return count == 0;
}

inline bool PuzzlePanel::isWaiting()
{
    if (waitTimer == 0)
        return false;
    waitTimer--;
    if (waitTimer < 0)
        waitTimer = 0;
    return true;
}

void PuzzlePanel::checkMistake()
{
    if (busy || phase == FINISH)
        return;
    if (usedTurns < solutionLength)
        return;
    Sound::playSFX(Sound::SFX_SYS_BUZZER);
    startSurprise();
    if (hearts > 1) {
        phase = SHOW_MISTAKES;
        blinkMistakes();
    } else {
        solved = false;
        blinkMistakes();
        phase = FINISH;
        finishTimer = 80;
    }
}

void PuzzlePanel::turnSolution()
{
    if (isWaiting())
        return;
    if (shownTurns >= solutionLength) {
        finishTimer = 80;
        phase = FINISH;
        solved = false;
        return;
    }
    s32 panel = solution[shownTurns];
    turnAround(panel, false);
    startPointer(panel);
    turnDelays[panel] = 0;
    waitTimer = 48;
    shownTurns++;
}

void PuzzlePanel::turnToStart()
{
    if (isWaiting() || isTurning())
        return;
    s32 sides[MAX_PANELS];
    for (s32 i = 0; i < MAX_PANELS; i++)
        sides[i] = 0;
    for (s32 i = 0; i < panelCount; i++)
        sides[i] = goals[goal][i];
    for (s32 i = 0; i < solutionLength; i++) {
        Area area = getArea(solution[i]);
        for (s32 y = 0; y < area.height; y++) {
            for (s32 x = 0; x < area.width; x++)
                sides[size * (area.top + y) + area.left + x] ^= 1;
        }
    }
    for (s32 i = 0; i < panelCount; i++) {
        if (panelSides[i] != sides[i]) {
            panelStates[i] = PANEL_TURN;
            panelSides[i] ^= 1;
            panelsDone[i] = true;
        }
    }
    waitTimer = 64;
    solutionStep = TURN_SOLUTION;
    shownTurns = 0;
}

void PuzzlePanel::turnAll()
{
    if (isWaiting())
        return;
    for (s32 i = 0; i < panelCount; i++) {
        panelStates[i] = PANEL_TURN;
        panelSides[i] ^= 1;
        panelsDone[i] = true;
    }
    solutionStep = TURN_TO_START;
    waitTimer = 32;
}

void PuzzlePanel::waitForTouch()
{
    if (busy)
        return;
    const Touch::State& touch = Touch::consoles[Touch::localConsoleID];
    if (!Touch::isPressed(touch))
        return;
    s32 x = touch.x - 232;
    s32 y = touch.y - 16;
    if (x < -15 || x > 15 || y < -12 || y > 12)
        return;
    solutionStep = TURN_ALL;
    phase = SHOW_SOLUTION;
    waitTimer = 32;
}

void PuzzlePanel::updateSolution()
{
    (this->*solutionFunctions[solutionStep])();
    updatePointer();
}

void PuzzlePanel::takeBackTouch()
{
    if (isWaiting() || isTurning())
        return;
    if (touchCount == NO_TOUCHES_LEFT) {
        touchCount = 0;
        phase = PLAY;
        showSign();
        resetTurnsLeft();
        return;
    }
    touchCount--;
    if (touchCount == NO_TOUCHES_LEFT) {
        touchCount = 0;
        phase = PLAY;
        usedTurns = 0;
        showSign();
        resetTurnsLeft();
        return;
    }
    s32 panel = touches[touchCount];
    turnAround(panel, true);
    turnDelays[panel] = 0;
    Sound::playGameSFX(Sound::SFX_MGS_PNLBACK);
}

void PuzzlePanel::drawPanels()
{
    for (s32 i = 0; i < panelCount; i++) {
        if (!panelsVisible[i])
            continue;
        s32 priority = 0;
        if (phase == FINISH)
            priority = 1;
        s32 x = panelX[i] >> 12;
        s32 y = panelY[i] >> 12;
        s32 picture = panelSides[i] * 3;
        if (panelStates[i] == PANEL_TURN)
            picture = turningPictures[panelSides[i]][turnFrames[i]];
        drawSpriteOnLower(panelPictures[picture], x, y, OWN_PALETTE, priority, NULL);
        if (phase == SHOW_GOAL)
            drawSpriteOnUpper(panelPictures[goalSides[i] * 3 + goalFrame], x, y, NULL);
        else
            drawSpriteOnUpper(panelPictures[goalSides[i] * 3], x, y, NULL);
    }
}

void PuzzlePanel::blinkMistakes()
{
    for (s32 i = 0; i < panelCount; i++) {
        if (panelSides[i] != goalSides[i]) {
            panelStates[i] = PANEL_BLINK;
            panelTimers[i] = 0;
        }
    }
}

void PuzzlePanel::checkSolved()
{
    if (busy || !isGoalReached())
        return;
    phase = FINISH;
    solved = true;
    finishTimer = 64;
}

void PuzzlePanel::updateHitSound()
{
    if (!busy || hitTimer == 0)
        return;
    hitTimer--;
    if (hitTimer == 0 && isGoalReached())
        Sound::playGameSFX(Sound::SFX_MGS_SITAHIT);
}

void PuzzlePanel::checkTouch()
{
    if (busy)
        return;
    const Touch::State& touch = Touch::consoles[Touch::localConsoleID];
    if (!Touch::isPressed(touch))
        return;
    for (s32 i = 0; i < panelCount; i++) {
        s32 x = touch.x - (panelX[i] >> 12);
        s32 y = touch.y - (panelY[i] >> 12);
        if (x < -PANEL_RADIUS || x > PANEL_RADIUS || y < -PANEL_RADIUS || y > PANEL_RADIUS)
            continue;
        touches[touchCount] = i;
        touchCount++;
        turnAround(i, false);
        turnDelays[i] = 0;
        hitTimer = 40;
        usedTurns++;
        Sound::playGameSFX(Sound::SFX_MGS_PNLTURN);
        countTurn();
        return;
    }
}

void PuzzlePanel::showPanels()
{
    for (s32 i = 0; i < panelCount; i++)
        panelsVisible[i] = true;
}

void PuzzlePanel::flipAround(s32 panel)
{
    Area area = getArea(panel);
    for (s32 y = 0; y < area.height; y++) {
        for (s32 x = 0; x < area.width; x++)
            panelSides[size * (area.top + y) + area.left + x] ^= 1;
    }
}

// Turns random panels over, from the goal on. Again when one comes twice, when nothing has changed or it is a puzzle that
// the player had not long ago.
void PuzzlePanel::makePuzzle()
{
    bool usable;
    do {
        solutionLength = 0;
        for (s32 i = 0; i < panelCount; i++) {
            panelX[i] = FX32(panelsX[size - 4][i]);
            panelY[i] = FX32(panelsY[size - 4][i]);
            panelSides[i] = goals[goal][i];
            goalSides[i] = goals[goal][i];
        }
        for (s32 i = 0; i < turnCount; i++) {
            u32 panel = getRandomBelow(panelCount);
            flipAround(panel);
            solution[solutionLength] = panel;
            solutionLength++;
        }
        usable = !isGoalReached();
        s32 twice = 0;
        for (s32 i = 0; i < turnCount; i++) {
            for (s32 j = i + 1; j < turnCount; j++) {
                if (solution[i] == solution[j]) {
                    twice++;
                    break;
                }
            }
        }
        if (twice != 0)
            usable = false;
    } while (!rememberSolution() || !usable);
}

void PuzzlePanel::setupLevel()
{
    s32 number = score;
    while (number >= LEVEL_COUNT) {
        number = getRandomBelow(LEVEL_COUNT);
        if (number == level) {
            number += getRandomBelow(LEVEL_COUNT - 1) + 1;
            if (number >= LEVEL_COUNT)
                number -= LEVEL_COUNT;
        }
        hasGoal = false;
    }
    if (newGoals[number] != 0 || !hasGoal) {
        if (!hasGoal)
            hasGoal++;
        s32 newGoal = getRandomBelow(FIRST_GOAL_5);
        if (levelSizes[number] == 5)
            newGoal = getRandomBelow(FIRST_GOAL_6 - FIRST_GOAL_5) + FIRST_GOAL_5;
        if (levelSizes[number] == 6)
            newGoal = getRandomBelow(GOAL_COUNT - FIRST_GOAL_6) + FIRST_GOAL_6;
        if (newGoal == goal) {              // another one of the same size
            if (levelSizes[number] == 4) {
                newGoal = newGoal + getRandomBelow(3) + 1 & 3;
            } else if (levelSizes[number] == 6) {
                newGoal += getRandomBelow(7) + 1;
                if (newGoal >= GOAL_COUNT)
                    newGoal -= GOAL_COUNT - FIRST_GOAL_6;
            } else {
                newGoal += getRandomBelow(4) + 1;
                if (newGoal >= FIRST_GOAL_6)
                    newGoal -= FIRST_GOAL_6 - FIRST_GOAL_5;
            }
        }
        goal = newGoal;
    }
    size = levelSizes[number];
    panelCount = size * size;
    turnCount = levelTurns[number];
    level = number;
}

bool PuzzlePanel::rememberSolution()
{
    for (s32 i = 0; i < REMEMBERED_PUZZLES; i++) {
        bool different = false;
        for (s32 j = 0; j < REMEMBERED_TURNS; j++) {
            if (solution[j] != lastSolutions[i][j]) {
                different = true;
                break;
            }
        }
        if (!different)
            return false;
    }
    // Meant to move them down by one, but the first one gets copied to all the others.
    for (s32 i = 0; i < REMEMBERED_PUZZLES - 1; i++) {
        for (s32 j = 0; j < REMEMBERED_TURNS; j++)
            lastSolutions[i + 1][j] = lastSolutions[i][j];
    }
    for (s32 j = 0; j < REMEMBERED_TURNS; j++)
        lastSolutions[0][j] = solution[j];
    return true;
}

void PuzzlePanel::forgetSolutions()
{
    for (s32 i = 0; i < REMEMBERED_PUZZLES; i++) {
        for (s32 j = 0; j < REMEMBERED_TURNS; j++)
            lastSolutions[i][j] = NO_PANEL;
    }
}

void PuzzlePanel::clear()
{
    for (s32 i = 0; i < MAX_PANELS; i++) {
        panelX[i] = 0;
        panelY[i] = 0;
        turnFrames[i] = 0;
        panelTimers[i] = 0;
        turnDelays[i] = 0;
        panelSides[i] = 0;
        panelStates[i] = PANEL_STILL;
        goalSides[i] = 0;
        panelsVisible[i] = false;
        panelsDone[i] = false;
    }
    phase = START;
    busy = 0;
    finishTimer = 0;
    unk2D82 = 0;
    solutionLength = 0;
    usedTurns = 0;
    hearts = 0;
    for (s32 i = 0; i < 32; i++)
        solution[i] = NO_PANEL;
    for (s32 i = 0; i < 16; i++)
        touches[i] = 0;
    touchCount = 0;
    solutionStep = WAIT_FOR_TOUCH;
    signX = 0;
    signY = 0;
    signSpeed = 0;
    unk252C = 0;
    signTimer = 0;
    signState = SIGN_START;
    signVisible = false;
    signActive = false;
    pointerX = 0;
    pointerY = 0;
    pointerTimer = 0;
    pointerActive = false;
    pointerVisible = false;
    pointerState = 0;
    solved = false;
    unk2D86 = 0;
    hideSurprise();
    resetSphinxes();
    clearDust();
}

void PuzzlePanel::dropPanels()
{
    for (s32 i = 0; i < size; i++)
        panelStates[i] = PANEL_FALL;
}

// The first row falls onto the second one, which then falls too, and so on.
void PuzzlePanel::updatePanelFall(s32 panel)
{
    panelY[panel] += FX32(16);
    if ((panelY[panel] >> 12) >= SCREEN_BOTTOM + PANEL_RADIUS) {
        panelStates[panel] = PANEL_STILL;
        panelsVisible[panel] = false;
    }
    if (panelsDone[panel])
        return;
    s32 row = 0;
    s32 column = panel;
    while (column >= size) {
        column -= size;
        row++;
    }
    if (row == size - 1) {
        panelsDone[panel] = true;
        return;
    }
    s32 below = (row + 1) * size + column;
    if (((panelY[below] - panelY[panel]) >> 12) > 0)
        return;
    panelsDone[panel] = true;
    panelStates[below] = PANEL_FALL;
}

void PuzzlePanel::updatePanelBlink(s32 panel)
{
    panelTimers[panel]++;
    if ((panelTimers[panel] >> 3 & 1) == 0)
        panelsVisible[panel] = false;
    else
        panelsVisible[panel] = true;
    if (panelTimers[panel] < BLINK_FRAMES)
        return;
    panelTimers[panel] = 0;
    panelStates[panel] = PANEL_STILL;
    panelsVisible[panel] = true;
}

void PuzzlePanel::updatePanelTurn(s32 panel)
{
    busy++;
    if (turnDelays[panel] != 0) {
        turnDelays[panel]--;
        if (turnDelays[panel] < 0)
            turnDelays[panel] = 0;
        return;
    }
    panelTimers[panel]++;
    s32 duration = panelsDone[panel] ? 4 : 8;
    if (panelTimers[panel] < duration)
        return;
    panelTimers[panel] = 0;
    turnFrames[panel]++;
    if (turnFrames[panel] >= FULL_TURN_FRAMES) {
        turnFrames[panel] = 0;
        panelStates[panel] = PANEL_STILL;
    }
}

void PuzzlePanel::updatePanelStill(s32 panel)
{
    panelsDone[panel] = false;
}

// ---------------------------------------------------------------- the phases

void PuzzlePanel::updateGameOver()
{
    updatePanels();
    if (finishTimer == 0)
        return;
    finishTimer--;
    if (finishTimer > 0)
        return;
    finishTimer = 0;
    startEndSequence(EndSequence::GAME_OVER);
    hidePauseHint();
    heartsVisible = false;
    hideSign();
}

void PuzzlePanel::updateFinish()
{
    updateSign();
    s32 moving = 0;
    for (s32 i = 0; i < panelCount; i++) {
        (this->*panelFunctions[panelStates[i]])(i);
        if (panelStates[i] != PANEL_STILL)
            moving++;
    }
    if (moving != 0)
        return;
    if (finishTimer != 0) {
        finishTimer--;
        if (!solved && Touch::isPressed(Touch::consoles[Touch::localConsoleID]))
            finishTimer = 0;
        if (finishTimer > 0)
            return;
        finishTimer = 0;
        if (solved) {
            startSphinxes();
            startEndSequence(EndSequence::CLEAR);
            hideSign();
            heartsVisible = false;
            hidePauseHint();
            addStar();
            setPoints(getStars());
        } else {
            finishTimer = 16;
            phase = GAME_OVER;
            dropPanels();
        }
        return;
    }
    updateSphinxes();
    unk2D86++;
}

void PuzzlePanel::updateShowSolution()
{
    updateSign();
    updateSolution();
    updatePanels();
}

void PuzzlePanel::updateTakeBack()
{
    updateSign();
    busy = 1;
    takeBackTouch();
    updatePanels();
}

void PuzzlePanel::updateShowMistakes()
{
    updateSign();
    s32 moving = 0;
    busy = 1;
    for (s32 i = 0; i < panelCount; i++) {
        s32 state = panelStates[i];
        (this->*panelFunctions[state])(i);
        if (state != PANEL_STILL)
            moving++;
    }
    if (moving != 0)
        return;
    phase = TAKE_BACK;
    waitTimer = 64;
}

void PuzzlePanel::updatePlay()
{
    checkTouch();
    updateSign();
    busy = 0;
    updatePanels();
    updateHitSound();
    checkSolved();
    checkMistake();
}

void PuzzlePanel::updateShowGoal()
{
    if (signDone == 0) {
        updateSign();
        goalTimer = 0;
        goalFrame = 2;
        return;
    }
    goalTimer++;
    if (goalTimer >= 8) {
        goalTimer = 0;
        goalFrame--;
    }
    if (goalFrame == 0)
        phase = PLAY;
}

void PuzzlePanel::updateStart()
{
    startSign();
    phase = SHOW_GOAL;
    signDone = 0;
}

void PuzzlePanel::restart(s32 step)
{
    if (step == EndSequence::CLEAR) {
        setScore(score + 1);
    } else {
        setScore(0);
        setStars(0);
        setPoints(getStars());
    }
    removeBanners(Banner::ALL_KINDS);
    clear();
    setupLevel();
    makePuzzle();
    showSurprise();
    hearts = MAX_HEARTS;
    phase = START;
    showBanner(Banner::LEVEL, 128, 64, ON_LOWER, OWN_PRIORITY, Banner::USUAL_MOTION);
    setSubBG0Offset(0, 0);
    visiblePlanesSub &= ~GX_PLANE_BG0;
}

s32 PuzzlePanel::onRender()
{
    drawStars();
    drawHearts();
    drawSign();
    drawDust();
    drawPointer();
    drawPanels();
    return 1;
}

s32 PuzzlePanel::onUpdate()
{
    (this->*phaseFunctions[phase])();
    updateSurprise();
    updateDust();
    return 1;
}

s32 PuzzlePanel::onCreate()
{
    visiblePlanes |= GX_PLANE_BG3;
    G2_SetBG3Priority(1);
    G2_BG3Mosaic(false);
    G2_SetBG3Offset(0, 0);
    G2_SetBG3Priority(1);
    G2_SetBG3Control(GX_BGCNT(0, 0, 18, 4, 0));
    void* file = FS::loadExtFile(FILE_PANEL_BG_TILES);
    MI_UncompressLZ16(file, (u8*)G2_GetBG3CharPtr() + PANEL_BG_TILES_OFFSET);
    FS::unloadFile(file);
    file = FS::loadExtFile(FILE_PANEL_BG_PALETTE);
    GX_LoadBGPltt(file, PANEL_BG_PALETTE_OFFSET, 0x60);
    FS::unloadFile(file);
    file = FS::loadExtFile(FILE_PANEL_UPPER_SCREEN);
    GX_LoadBG3Scr(file, 0, 0x800);
    FS::unloadFile(file);

    // The sphinxes start below the upper screen.
    visiblePlanes |= GX_PLANE_BG2;
    G2_BG2Mosaic(false);
    G2_SetBG2Offset(0, 0);
    G2_SetBG2Priority(1);
    G2_SetBG2Control(GX_BGCNT(2, 0, 20, 4, 0));
    MIi_CpuClear16(EMPTY_TILE, G2_GetBG2ScrPtr(), 0x1000);
    file = FS::loadExtFile(FILE_SPHINX_SCREEN);
    GX_LoadBG2Scr(file, 0x800, 0x800);
    FS::unloadFile(file);

    void* tiles = FS::loadExtFile(FILE_PANEL_SPRITE_TILES);
    void* palette = FS::loadExtFile(FILE_PANEL_SPRITE_PALETTE);
    MI_UncompressLZ16(tiles, (void*)GX_VRAM_OBJ);
    GX_LoadOBJPltt(palette, 0, 0x100);

    visiblePlanesSub |= GX_PLANE_BG3;
    G2S_SetBG3Priority(1);
    G2S_BG3Mosaic(false);
    G2S_SetBG3Offset(0, 0);
    G2S_SetBG3Priority(1);
    G2S_SetBG3Control(GX_BGCNT(0, 0, 2, 4, 0));
    file = FS::loadExtFile(FILE_PANEL_BG_TILES);
    MI_UncompressLZ16(file, (u8*)G2S_GetBG3CharPtr() + PANEL_BG_TILES_OFFSET);
    FS::unloadFile(file);
    file = FS::loadExtFile(FILE_PANEL_BG_PALETTE);
    GXS_LoadBGPltt(file, PANEL_BG_PALETTE_OFFSET, 0x60);
    FS::unloadFile(file);
    file = FS::loadExtFile(FILE_PANEL_LOWER_SCREEN);
    GXS_LoadBG3Scr(file, 0, 0x800);
    FS::unloadFile(file);

    visiblePlanesSub |= GX_PLANE_BG2;
    G2S_BG2Mosaic(false);
    G2S_SetBG2Offset(0, 0);
    G2S_SetBG2Priority(1);
    G2S_SetBG2Control(GX_BGCNT(2, 0, 4, 4, 0));
    MIi_CpuClear16(EMPTY_TILE, G2S_GetBG2ScrPtr(), 0x1000);
    file = FS::loadExtFile(FILE_SPHINX_SCREEN);
    GXS_LoadBG2Scr(file, 0, 0x800);
    FS::unloadFile(file);

    G2S_SetBG0Priority(0);
    G2S_SetBG0Control(GX_BGCNT(0, 0, 6, 4, 0));
    file = FS::loadExtFile(FILE_SURPRISED_SPHINX_SCREEN);
    GXS_LoadBG0Scr(file, 0, 0x800);
    FS::unloadFile(file);

    MI_UncompressLZ16(tiles, (void*)GXS_VRAM_OBJ);
    GXS_LoadOBJPltt(palette, 0, 0x100);
    FS::unloadFile(tiles);
    FS::unloadFile(palette);

    removeBanners(Banner::ALL_KINDS);
    clear();
    forgetSolutions();
    hasGoal = false;
    goal = NO_GOAL;
    setupLevel();
    makePuzzle();
    startSign();
    showSurprise();
    phase = SHOW_GOAL;
    signDone = 0;
    hearts = MAX_HEARTS;
    setScreenGap(32);
    showBanner(Banner::LEVEL, 128, 64, ON_LOWER, OWN_PRIORITY, Banner::USUAL_MOTION);
    stars = 0;
    return 1;
}

Object* PuzzlePanel::create()
{
    return new PuzzlePanel;
}

}
