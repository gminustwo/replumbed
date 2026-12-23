// ov128
#include "Minigame/Games/MariosSlides.hpp"
#include "Graphics/SpriteList.hpp"
#include "Minigame/Banner.hpp"
#include "Minigame/GameFiles.hpp"
#include "Minigame/GamePictures.hpp"
#include "Minigame/Program.hpp"
#include "Minigame/Sound.hpp"
#include "Nitro/Gx.hpp"
#include "Nitro/Mi.hpp"
#include "System/FS.hpp"
#include "System/Heap.hpp"
#include "System/Touch.hpp"

namespace Minigame {

#define SPRITE_TILE_FILE 0xE200
#define SPRITE_PALETTE_FILE 0xE201
#define BG_SCREEN_FILE_SUB 0xE202
#define BG_TILE_FILE 0xE203
#define BG_PALETTE_FILE 0xE204
#define BG_SCREEN_FILE 0xE205

#define FIRST_SLIDE_X 32
#define LAST_SLIDE_X 224
#define SLIDE_DISTANCE 64
#define START_Y -212                            // where the Marios come from
#define BOTTOM_Y 152

#define ROUNDS_PER_LEVEL 5
#define LEVEL_COUNT 10
#define FIRST_RANDOM_LEVEL 4                    // after the last one: one of five, or the last one again
#define LAST_LEVEL (LEVEL_COUNT - 1)
#define MAX_POINTS 9999
#define MAX_LEVEL_SCORE 1999                    // GameScene::score, the level

#define PROGRESS_PER_PIXEL 16
#define MAX_SPEED 100
#define SPEED_UP 5

#define ARROW_WIDTH 16                          // the arrows at the edges of the lower screen
#define ARROW_TOP 64
#define ARROW_BOTTOM 128
#define ARROW_DELAY 5

#define DOTS_SIZE (MariosSlides::WIDTH * MariosSlides::HEIGHT)  // of the drawing on both screens, one byte each
#define DRAWING_SIZE 0x6000                     // the tiles of one screen's
#define SAVED_DRAWING 0xC000                    // where the copies without the draft are
#define SAVED_DRAWING_SUB 0x6000

#define END_FRAMES 60
#define STAR_FRAMES 180                         // that the stars fly at least, but a touch
#define STAR_TOUCH_FRAMES 60                    // counts after so many
#define GLITTER_FRAMES 16

#define PLANT_LAST_FRAME 12
#define STAR_LAST_FRAME 13
#define UPPER_LINE_COUNT 11

struct Place {
    s32 x;
    s32 y;
};

static const MariosSlides::Level levels[LEVEL_COUNT] = {
    { 1, 1, 1, 1, 0, 0, 1 },
    { 1, 1, 3, 2, 0, 0, 1 },
    { 2, 2, 1, 1, 0, 3, 1 },
    { 1, 1, 4, 2, 1, 0, 0 },
    { 3, 3, 3, 1, 0, 2, 1 },
    { 2, 2, 3, 2, 0, 2, 1 },
    { 1, 1, 6, 2, 1, 0, 1 },
    { 3, 3, 4, 1, 0, 1, 1 },
    { 2, 1, 1, 1, 0, 3, 1 },
    { 3, 2, 4, 2, 0, 4, 0 }
};

static GXOamAttr plant0[] = {
    SPRITE(-17, -32, SPRITE_32X32, 0, 3),
    LAST_SPRITE(-16, 0, SPRITE_32X16, 90, 2)
};

static GXOamAttr plant1[] = {
    SPRITE(-21, -32, SPRITE_32X32, 4, 3),
    SPRITE(11, -32, SPRITE_8X32, 8, 3),
    LAST_SPRITE(-16, 0, SPRITE_32X16, 90, 2)
};

static GXOamAttr plant2[] = {
    SPRITE(-21, -32, SPRITE_32X32, 9, 3),
    SPRITE(11, -32, SPRITE_8X32, 13, 3),
    LAST_SPRITE(-16, 0, SPRITE_32X16, 90, 2)
};

static GXOamAttr plant3[] = {
    SPRITE(-20, -32, SPRITE_32X32, 14, 3),
    SPRITE(12, -32, SPRITE_8X32, 18, 3),
    LAST_SPRITE(-16, 0, SPRITE_32X16, 90, 2)
};

// A Piranha Plant that opens and closes its mouth.
static GXOamAttr* plantPictures[4] = { plant0, plant1, plant2, plant3 };

static GXOamAttr glitter3[] = { LAST_SPRITE(-8, -8, SPRITE_8X8, 127, 0) };
static GXOamAttr glitter2[] = { LAST_SPRITE(-8, -8, SPRITE_8X8, 95, 0) };
static GXOamAttr glitter1[] = { LAST_SPRITE(-8, -8, SPRITE_8X8, 63, 0) };
static GXOamAttr glitter0[] = { LAST_SPRITE(-8, -8, SPRITE_8X8, 31, 0) };

static GXOamAttr* glitterPictures[4] = { glitter0, glitter1, glitter2, glitter3 };

static inline bool isSlide(s32 x)
{
    return x == 32 || x == 96 || x == 160 || x == 224;
}

static inline s32 getRow(s32 y)
{
    return y - MariosSlides::TOP;
}

bool MariosSlides::isUnk2Set()
{
    return (u8)settings == 1;
}

void MariosSlides::onDisplaySetup()
{
}

void MariosSlides::placeGoals(s32 stars)
{
    if (stars > SLIDE_COUNT)
        stars = SLIDE_COUNT;
    for (s32 i = 0; i < stars; i++)
        goals[i] = STAR;
    for (s32 i = stars; i < SLIDE_COUNT; i++)
        goals[i] = PLANT;
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        s32 other = getRandomBelow(SLIDE_COUNT);
        s32 goal = goals[i];
        goals[i] = goals[other];
        goals[other] = goal;
    }
}

void MariosSlides::clearDraft()
{
    for (s32 x = 0; x < WIDTH; x++) {
        for (s32 row = 0; row < HEIGHT; row++) {
            if (draft[x][row] != NO_LINE)
                draft[x][row] = NO_LINE;
        }
    }
    restoreScreens();
    startFound = false;
}

inline bool MariosSlides::isOccupied(s32 x, s32 y) const
{
    return lines[x][getRow(y)] >= LOWER_LINE;
}

void MariosSlides::drawDot(s32 x, s32 y, s32 color, s32 size)
{
    if (checksLine == true) {
        if (isOccupied(x, y))
            blocked = true;
        // A slanting step mustn't slip through a slanting line.
        if ((x == lastDot.x - 1 || x == lastDot.x + 1) && (y == lastDot.y - 1 || y == lastDot.y + 1)) {
            if (isOccupied(lastDot.x, y) || isOccupied(x, lastDot.y))
                blocked = true;
        }
        lastDot.x = x;
        lastDot.y = y;
        return;
    }
    if (drawsLine == true) {
        GameScene::drawDot(x, y, color, 4);
        if (x >= 0 && x < WIDTH && y >= TOP && y < TOP + HEIGHT)
            lines[x][getRow(y)] = lineNumber;
        return;
    }
    if (endFound == true) {
        GameScene::drawDot(x, y, color, 2);
        return;
    }

    s32 row = getRow(y);
    bool inside = x >= 0 && x < WIDTH && row >= 0 && row < HEIGHT;
    if (drawsBoard) {
        GameScene::drawDot(x, y, color, 4);
        if (inside)
            lines[x][row] = lineNumber;
    } else if (!inside) {
        GameScene::drawDot(x, y, color, 4);
        return;
    } else if (isSlide(x)) {
        if (!startFound) {
            startFound = true;
            lineStart.x = x;
            lineStart.y = y;
            lineEnd.x = x;
            lineEnd.y = y;
        } else if (!endFound) {
            if (x == lineStart.x) {
                lineEnd.y = y;
            } else {
                endFound = true;
                lineEnd.x = x;
                lineEnd.y = y;
            }
        }
        return;
    } else if (!startFound) {
        GameScene::drawDot(x, y, color, 2);
        return;
    } else if ((draft[x][row] != NO_LINE && draft[x][row] != lineNumber) ||
               (lines[x][row] != NO_LINE && lines[x][row] != lineNumber)) {
        startFound = false;                     // there is another line: this one gets rejected
        endFound = true;
        return;
    }
    // The slides begin above the first row: then this writes before it. The draft is cleared after that.
    GameScene::drawDot(x, y, color, 2);
    draft[x][row] = lineNumber;
}

void MariosSlides::updateArrows()
{
    if (Touch::isPressed(Touch::consoles[Touch::localConsoleID])) {
        touchesArrow = false;
        arrowFrames = 0;
    }
    const Touch::State& stylus = Touch::consoles[Touch::localConsoleID];
    if (!stylus.down) {
        hurries = false;
        arrowFrames = 0;
        return;
    }
    if ((stylus.x < ARROW_WIDTH || stylus.x >= WIDTH - ARROW_WIDTH) && stylus.y >= ARROW_TOP && stylus.y < ARROW_BOTTOM) {
        if (arrowFrames < ARROW_DELAY) {
            arrowFrames++;
            hurries = false;
        } else {
            hurries = true;
        }
        touchesArrow = true;
        return;
    }
    hurries = false;
    touchesArrow = false;
    arrowFrames = 0;
}

inline void MariosSlides::rejectLine()
{
    if (!touchesArrow && !unk36E1)
        Sound::playSFX(Sound::SFX_SYS_BUZZER);
    clearDraft();
    lineStart.x = -1;
    lineStart.y = -1;
    lineEnd.x = -1;
    lineEnd.y = -1;
}

inline void MariosSlides::clearDots(u8 (*dots)[HEIGHT])
{
    for (s32 x = 0; x < WIDTH; x++) {
        for (s32 row = 0; row < HEIGHT; row++)
            dots[x][row] = NO_LINE;
    }
}

// 0 <= from < to, both not included.
static inline bool isWithin(s32 x, s32 from, s32 to)
{
    return x > from && x < to;
}

// The stylus is off the screen: a line that nearly goes from one slide to the next is good enough.
inline void MariosSlides::findLine(s32 lastX, s32 lastY)
{
    if (touchStart.x == -1 || touchStart.y == -1 || lastX == -1 || lastY == -1)
        return;
    if (!startFound) {
        if (MATH_ABS(lastX - touchStart.x) < 16 && MATH_ABS(lastY - touchStart.y) < 16)
            return;
        for (s32 left = FIRST_SLIDE_X; left < LAST_SLIDE_X; left += SLIDE_DISTANCE) {
            s32 middle = left + SLIDE_DISTANCE / 2;
            s32 right = left + SLIDE_DISTANCE;
            if (isWithin(lastX, left, middle) && isWithin(touchStart.x, middle, right)) {
                lineStart.x = right;
                lineStart.y = touchStart.y;
                lineEnd.x = left;
                lineEnd.y = touch.y;
            } else if (isWithin(lastX, middle, right) && isWithin(touchStart.x, left, middle)) {
                lineStart.x = left;
                lineStart.y = touchStart.y;
                lineEnd.x = right;
                lineEnd.y = touch.y;
            }
        }
        if (lineStart.x >= 0 && lineEnd.x >= 0 && !isBlocked(Vec2(lineStart.x, lineStart.y), Vec2(lineEnd.x, lineEnd.y))) {
            startFound = true;
            endFound = true;
        }
    } else if (!endFound) {
        s32 fromLast = lastX - lineStart.x;
        s32 fromFirst = touchStart.x - lineStart.x;
        if (MATH_ABS(fromLast) >= MATH_ABS(fromFirst)) {
            if (MATH_ABS(fromLast) >= SLIDE_DISTANCE / 2) {
                lineEnd.x = lastX < lineStart.x ? lineStart.x - SLIDE_DISTANCE : lineStart.x + SLIDE_DISTANCE;
                lineStart.y = lineEnd.y;
                lineEnd.y = touch.y;
            }
        } else if (MATH_ABS(fromFirst) >= SLIDE_DISTANCE / 2) {
            lineEnd.x = touchStart.x < lineStart.x ? lineStart.x - SLIDE_DISTANCE : lineStart.x + SLIDE_DISTANCE;
            lineEnd.y = touchStart.y;
        }
        if (lineStart.x >= 0 && lineEnd.x >= 0 && !isBlocked(Vec2(lineStart.x, lineStart.y), Vec2(lineEnd.x, lineEnd.y)))
            endFound = true;
    }
}

// Draws the new line for good; false when it is rejected.
inline bool MariosSlides::addLine()
{
    if (!startFound || !endFound) {
        rejectLine();
        return false;
    }
    if (lineEnd.x == lineStart.x) {             // back to the same slide
        restoreScreens();
        clearDots(draft);
        return true;
    }

    Vec2 from(lineStart.x, lineStart.y);
    Vec2 to(lineEnd.x, lineEnd.y);
    s32 way = from.x < to.x ? 1 : -1;
    from.x += 2 * way;                          // not on the slides
    to.x -= 2 * way;
    if (isBlocked(Vec2(from.x, from.y), Vec2(to.x, to.y)) == true) {
        rejectLine();
        return false;
    }
    // Another line mustn't begin at the same place on the other side of a slide.
    if (lines[lineEnd.x + way][getRow(lineEnd.y)] != NO_LINE || lines[lineStart.x - way][getRow(lineStart.y)] != NO_LINE) {
        rejectLine();
        return false;
    }
    clearDraft();
    drawsLine = true;
    drawLine(from.x, from.y, to.x, to.y, lineColor, 1);
    drawLine(from.x - way, from.y, from.x - way, from.y, lineColor, 1);
    drawLine(to.x + way, to.y, to.x + way, to.y, lineColor, 1);
    drawsLine = false;
    saveScreens();
    lineNumber++;
    Sound::playGameSFX(Sound::SFX_MGT_AMIDA_LINE);
    return true;
}

void MariosSlides::updateLine()
{
    if (lineNumber >= LAST_LINE || unk36E1 == true)
        return;
    const Touch::State& stylus = Touch::consoles[Touch::localConsoleID];
    s32 lastX = touch.x;
    s32 lastY = touch.y;
    if (stylus.down) {
        s32 x = stylus.x;
        s32 y = stylus.y;
        if (x < 0 || x >= WIDTH || y < 0 || y >= bottom || touchesArrow)
            return;
        touch.x = x;
        touch.y = y;
        if (touchStart.x == -1 || touchStart.y == -1) {
            touchStart.x = x;
            touchStart.y = y;
            Sound::playSFXAt(Sound::SFX_MGT_AMIDA_DRAW, touchStart.x << 12);
        }
        if (lastX == -1 && lastY == -1)
            return;
        if (lastX == touch.x && lastY == touch.y) {
            rests = true;
            return;
        }
        drawLine(lastX, lastY, touch.x, touch.y, lineColor, 1);
        s32 sound = rests == true ? Sound::SFX_MGT_AMIDA_DRAW_LV_1 : Sound::SFX_MGT_AMIDA_DRAW_LV;
        drawSound = Sound::runSound(drawSound, Sound::SFX_ARCHIVE, sound, Sound::SET_PAN, 0, 0,
                                    Sound::getPan(touch.x << 12), 0);
        return;
    }
    if (stylus.changed) {
        findLine(lastX, lastY);
        if (!addLine())
            return;
    }
    touch.x = -1;
    touch.y = -1;
    touchStart.x = -1;
    touchStart.y = -1;
    startFound = false;
    endFound = false;
    rests = false;
}

u8 MariosSlides::isBlocked(Vec2 from, Vec2 to)
{
    blocked = false;
    checksLine = true;
    lastDot.x = from.x;
    lastDot.y = from.y;
    drawLine(from.x, from.y, to.x, to.y, lineColor, 1);
    checksLine = false;
    return blocked;
}

// ---------------------------------------------------------------- the Marios' ways

// The lower, the higher it sounds.
inline s32 MariosSlides::getPitch(s32 mario) const
{
    return (marios[mario].y - START_Y) * 500 / (bottom - START_Y);
}

bool MariosSlides::step(s32 mario, s32 direction)
{
    s32 x = marios[mario].x;
    s32 row = getRow(marios[mario].y);
    switch (direction) {
    case UP_LEFT:
        x--;
        row--;
        break;
    case UP:
        row--;
        break;
    case UP_RIGHT:
        x++;
        row--;
        break;
    case LEFT:
        x--;
        break;
    case RIGHT:
        x++;
        break;
    case DOWN_LEFT:
        x--;
        row++;
        break;
    case DOWN:
        row++;
        break;
    case DOWN_RIGHT:
        x++;
        row++;
        break;
    default:
        return false;
    }
    if (marioLines[mario] >= FIRST_LINE) {
        if (lines[x][row] != marioLines[mario])
            return false;
        directions[mario] = direction;
        marios[mario].x = x;
        marios[mario].y = row + TOP;
        return true;
    }
    if (lines[x][row] < FIRST_LINE)
        return false;
    directions[mario] = direction;              // off a slide
    marioLines[mario] = lines[x][row];
    marios[mario].x = x;
    marios[mario].y = row + TOP;
    Sound::playSFX(Sound::SFX_MGS_TURN1, Sound::SET_PITCH | Sound::SET_PAN, 0, getPitch(mario),
                   Sound::getPan(marios[mario].x << 12));
    return true;
}

// Back onto a slide.
inline void MariosSlides::leaveLine(s32 mario, s32 way, s32 pitch)
{
    marios[mario].x += way;
    directions[mario] = DOWN;
    marioLines[mario] = SLIDE;
    Sound::playSFX(Sound::SFX_MGS_TURN2, Sound::SET_PITCH | Sound::SET_PAN, 0, pitch,
                   Sound::getPan(marios[mario].x << 12));
}

inline void MariosSlides::follow(s32 mario, s32 way1, s32 way2, s32 way3, s32 way4, s32 way5, s32 back)
{
    if (!step(mario, way1) && !step(mario, way2) && !step(mario, way3) && !step(mario, way4) && !step(mario, way5))
        directions[mario] = back;
}

// All Marios have come to a star.
inline void MariosSlides::finishRound()
{
    rounds++;
    points++;
    if (points > MAX_POINTS)
        points = MAX_POINTS;
    switch (levels[level].speedUp) {
    case 1:
        if (rounds % 2 == 0)
            speed += SPEED_UP;
        break;
    case 2:
        speed += SPEED_UP;
        break;
    }
    if (speed > MAX_SPEED)
        speed = MAX_SPEED;
    if (rounds >= ROUNDS_PER_LEVEL) {
        endTimer = END_FRAMES;
        state = ENDING;
        won = true;
    } else {
        state = NEXT_ROUND;
    }
}

void MariosSlides::moveMarios()
{
    for (s32 i = 0; i < marioCount; i++) {
        if (delays[i] > 0)
            delays[i]--;
    }
    for (s32 i = 0; i < marioCount; i++) {
        if (delays[i] > 0)
            continue;
        if (marios[i].y > bottom) {
            if (arrived[i] == true)
                continue;
            bool star = false;
            for (s32 column = 0; column < SLIDE_COUNT; column++) {
                if (marios[i].x != column * SLIDE_DISTANCE + FIRST_SLIDE_X)
                    continue;
                if (goals[column] == STAR)
                    star = true;
                else
                    eaten[column] = true;
            }
            if (!star) {
                Sound::playSFXAt(Sound::SFX_MGT_AMIDA_NG, marios[i].x << 12);
                endTimer = END_FRAMES;
                state = ENDING;
                lost = true;
                return;
            }
            Sound::playSFXAt(Sound::SFX_MGT_AMIDA_OK, marios[i].x << 12);
            Sound::playSFXAt(Sound::SFX_MGS_MVJOY6, marios[i].x << 12);
            arrived[i] = true;
            if (++arrivedCount < marioCount)
                continue;
            finishRound();
            return;
        }
        if (marios[i].y < TOP || marios[i].y >= BOTTOM_Y) {
            marios[i].y++;
            continue;
        }
        if (marioLines[i] <= SLIDE) {
            marios[i].y++;
            if (!step(i, LEFT))
                step(i, RIGHT);
            continue;
        }

        s32 pitch = getPitch(i);
        switch (directions[i]) {
        case UP_LEFT:
            if (isSlide(marios[i].x - 1))
                leaveLine(i, -1, pitch);
            else
                follow(i, UP_LEFT, UP, LEFT, DOWN_LEFT, UP_RIGHT, DOWN_RIGHT);
            break;
        case UP:
            follow(i, UP, UP_LEFT, UP_RIGHT, LEFT, RIGHT, DOWN);
            break;
        case UP_RIGHT:
            if (isSlide(marios[i].x + 1))
                leaveLine(i, 1, pitch);
            else
                follow(i, UP_RIGHT, UP, RIGHT, UP_LEFT, DOWN_RIGHT, DOWN_LEFT);
            break;
        case LEFT:
            if (isSlide(marios[i].x - 1))
                leaveLine(i, -1, pitch);
            else
                follow(i, LEFT, UP_LEFT, DOWN_LEFT, UP, DOWN, RIGHT);
            break;
        case RIGHT:
            if (isSlide(marios[i].x + 1))
                leaveLine(i, 1, pitch);
            else
                follow(i, RIGHT, UP_RIGHT, DOWN_RIGHT, UP, DOWN, LEFT);
            break;
        case DOWN_LEFT:
            if (isSlide(marios[i].x - 1))
                leaveLine(i, -1, pitch);
            else
                follow(i, DOWN_LEFT, DOWN, LEFT, UP_LEFT, DOWN_RIGHT, UP_RIGHT);
            break;
        case DOWN:
            follow(i, DOWN, DOWN_LEFT, DOWN_RIGHT, LEFT, RIGHT, UP);
            break;
        case DOWN_RIGHT:
            if (isSlide(marios[i].x + 1))
                leaveLine(i, 1, pitch);
            else
                follow(i, DOWN_RIGHT, DOWN, RIGHT, DOWN_LEFT, UP_RIGHT, UP_LEFT);
            break;
        }
    }
}

// ---------------------------------------------------------------- rounds and levels

void MariosSlides::restoreScreens()
{
    MIi_CpuCopy16((u8*)G2_GetBG0CharPtr() + SAVED_DRAWING, G2_GetBG0CharPtr(), DRAWING_SIZE);
    MIi_CpuCopy16((u8*)G2S_GetBG0CharPtr() + SAVED_DRAWING_SUB, G2S_GetBG0CharPtr(), DRAWING_SIZE);
}

void MariosSlides::saveScreens()
{
    MIi_CpuCopy16(G2_GetBG0CharPtr(), (u8*)G2_GetBG0CharPtr() + SAVED_DRAWING, DRAWING_SIZE);
    MIi_CpuCopy16(G2S_GetBG0CharPtr(), (u8*)G2S_GetBG0CharPtr() + SAVED_DRAWING_SUB, DRAWING_SIZE);
}

void MariosSlides::startRound()
{
    unk36E1 = false;
    // The Marios don't begin on the same slides as in the round before.
    if (marioCount == 1) {
        s32 other = rounds == 0 ? getRandomBelow(SLIDE_COUNT) : getRandomBelow(SLIDE_COUNT - 1) + 1;
        s32 column = columns[0];
        columns[0] = columns[other];
        columns[other] = column;
    } else {
        u8 usedBefore[SLIDE_COUNT];
        for (s32 i = 0; i < SLIDE_COUNT; i++)
            usedBefore[i] = false;
        for (s32 i = 0; i < marioCount; i++)
            usedBefore[columns[i]] = true;
        bool same = true;
        do {
            u8 used[SLIDE_COUNT];
            for (s32 i = 0; i < SLIDE_COUNT; i++)
                used[i] = false;
            for (s32 i = 0; i < SLIDE_COUNT; i++)
                columns[i] = i;
            for (s32 i = 0; i < SLIDE_COUNT; i++) {
                s32 other = getRandomBelow(SLIDE_COUNT);
                s32 column = columns[i];
                columns[i] = columns[other];
                columns[other] = column;
            }
            for (s32 i = 0; i < marioCount; i++)
                used[columns[i]] = true;
            if (rounds == 0) {
                same = false;
            } else {
                for (s32 i = 0; i < SLIDE_COUNT && same; i++)
                    same = used[i] == usedBefore[i];
            }
        } while (same);
    }
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        delays[i] = i * levels[level].delay * 60;
        marios[i].x = columns[i] * SLIDE_DISTANCE + FIRST_SLIDE_X;
        marios[i].y = START_Y;
        directions[i] = NOWHERE;
        marioLines[i] = NO_LINE;
        arrived[i] = false;
    }
    arrivedCount = 0;
    roundTimer = 0;
}

void MariosSlides::startLevel()
{
    // From the slide on the left to the next one; 32 pixels higher than here.
    static const Place upperLines[UPPER_LINE_COUNT] = {
        { 32, -135 }, { 160, -135 }, { 96, -90 }, { 32, -45 }, { 160, -45 },
        { 96, -120 }, { 32, -105 }, { 160, -105 }, { 32, -75 }, { 160, -75 }, { 96, -60 }
    };

    won = false;
    lost = false;
    bool isRandom = false;
    if (points > MAX_POINTS)
        points = MAX_POINTS;
    s32 number = score;
    if (number >= LEVEL_COUNT) {
        isRandom = true;
        number = getRandomBelow(LAST_LEVEL - FIRST_RANDOM_LEVEL) + FIRST_RANDOM_LEVEL;
        if (number == level)
            number = LAST_LEVEL;
    }
    level = number;
    marioCount = levels[level].marioCount;
    speed = (levels[level].speed - 1) * 5 + 11;
    if (score >= 19) {
        speed += (score / 10 - 1) * 5;
        if (speed > MAX_SPEED)
            speed = MAX_SPEED;
    }

    MIi_CpuClear16(0, G2_GetBG0CharPtr(), DRAWING_SIZE);
    MIi_CpuClear16(0, G2S_GetBG0CharPtr(), DRAWING_SIZE);
    lineStart.x = -1;
    lineStart.y = -1;
    lineEnd.x = -1;
    lineEnd.y = -1;
    touch.x = -1;
    touch.y = -1;
    touchStart.x = -1;
    touchStart.y = -1;
    startFound = false;
    endFound = false;
    checksLine = false;
    blocked = false;
    rests = false;
    drawSound = 0;
    for (s32 i = 0; i < SLIDE_COUNT; i++)
        columns[i] = i;
    rounds = 0;
    startRound();
    placeGoals(levels[level].starCount);
    setScreenGap(32);

    // The slides and the lines that are there from the start.
    drawsBoard = true;
    lineNumber = SLIDE;
    for (s32 x = 0; x < WIDTH; x++) {
        for (s32 row = 0; row < HEIGHT; row++) {
            draft[x][row] = NO_LINE;
            lines[x][row] = NO_LINE;
        }
    }
    drawLine(32, START_Y, 32, bottom, lineColor, 1);
    drawLine(96, START_Y, 96, bottom, lineColor, 1);
    drawLine(160, START_Y, 160, bottom, lineColor, 1);
    drawLine(224, START_Y, 224, bottom, lineColor, 1);

    lineNumber++;
    s32 missing[UPPER_LINE_COUNT];
    for (s32 i = 0; i < UPPER_LINE_COUNT; i++)
        missing[i] = false;
    if (isRandom == true) {
        switch (levels[level].upperLines) {
        case 1:
            missing[getRandomBelow(5)] = true;
            break;
        case 2: {
            s32 count = getRandomBelow(3) + 1;
            for (s32 i = 0; i < count; i++)
                missing[getRandomBelow(UPPER_LINE_COUNT)] = true;
            break;
        }
        }
    }
    s32 lineCount = 0;
    switch (levels[level].upperLines) {
    case 1:
        lineCount = 5;
        break;
    case 2:
    case 3:
        lineCount = UPPER_LINE_COUNT;
        break;
    }
    for (s32 i = 0; i < lineCount; i++) {
        if (missing[i])
            continue;
        s32 x = upperLines[i].x;
        s32 y = upperLines[i].y - 32;
        drawLine(x, y, x + SLIDE_DISTANCE, y, lineColor, 1);
    }

    lineNumber++;
    if (levels[level].lowerLines == 1) {
        drawLine(96, 45, 160, 45, lineColor, 1);
        drawLine(32, 90, 96, 90, lineColor, 1);
        drawLine(160, 90, 224, 90, lineColor, 1);
    }
    drawsBoard = false;
    lineNumber++;
    clearDots(draft);
    saveScreens();

    unk3674 = 1;
    G2_BlendNone();
    G2S_BlendNone();
    showBanner(Banner::LEVEL, 128, 96, ON_UPPER, -1, Banner::USUAL_MOTION);
    bannerTimer = 60;
    state = PLAYING;
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        plantTimers[i] = 0;
        plantFrames[i] = 0;
        eaten[i] = false;
        starTimers[i] = 0;
        starFrames[i] = 0;
    }
    unk36C0 = 0;
    starTimer = 0;
    arrowFrames = 0;
    hurries = false;
    unk36E1 = false;
    touchesArrow = false;
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        goalPositions[i].x = FX32(FIRST_SLIDE_X + i * SLIDE_DISTANCE);
        goalPositions[i].y = FX32(176);
        goalVelocities[i].x = 0;
        goalVelocities[i].y = 0;
    }
    starFlightTime = 0;
    for (s32 i = 0; i < MAX_GLITTER; i++) {
        glitter[i].active = false;
        glitter[i].timer = 0;
    }
}

// ---------------------------------------------------------------- every frame

void MariosSlides::draw()
{
    static const s32 plantAnimation[PLANT_LAST_FRAME + 1] = { 0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1, 0 };

    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        if (goals[i] != PLANT) {
            if (++starTimers[i] >= 6) {
                starTimers[i] = 0;
                if (++starFrames[i] > STAR_LAST_FRAME)
                    starFrames[i] = 0;
            }
            drawPictureOnBoth(spinningStarPictures[starFrames[i]], goalPositions[i].x >> 12, (goalPositions[i].y >> 12) - 4,
                              -1, 0);
            continue;
        }
        bool isLast = plantFrames[i] >= PLANT_LAST_FRAME;
        s32 duration = eaten[i] ? (isLast ? 5 : 2) : (isLast ? 6 : 4);
        if (++plantTimers[i] >= duration) {
            plantTimers[i] = 0;
            plantFrames[i] = isLast ? 0 : plantFrames[i] + 1;
        }
        drawPictureOnBoth(plantPictures[plantAnimation[plantFrames[i]]], i * SLIDE_DISTANCE + FIRST_SLIDE_X, 184, -1, 0);
    }
    for (s32 i = 0; i < marioCount; i++)
        drawPictureOnBoth(marioHeadPicture, marios[i].x, marios[i].y, -1, 0);
    drawPictureOnBoth(downArrowsPicture, 8, 96, -1, 0);
    drawPictureOnBoth(downArrowsPicture, 248, 96, -1, 0);
}

inline void MariosSlides::drawStarFlight()
{
    // One number for each picture, but the game takes the star's own number for it.
    static const s32 starTimes[STAR_LAST_FRAME + 1] = { 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1 };

    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        if (goals[i] == PLANT)
            continue;
        if (++starTimers[i] >= starTimes[i]) {
            starTimers[i] = 0;
            if (++starFrames[i] > STAR_LAST_FRAME)
                starFrames[i] = 0;
        }
        drawPictureOnBoth(spinningStarPictures[starFrames[i]], goalPositions[i].x >> 12, (goalPositions[i].y >> 12) - 4, -1, 0);
    }
    for (s32 i = 0; i < MAX_GLITTER; i++) {
        if (glitter[i].active) {
            drawPictureOnBoth(glitterPictures[glitter[i].timer / 4], glitter[i].position.x >> 12, glitter[i].position.y >> 12,
                              -1, 0);
        }
    }
}

s32 MariosSlides::onRender()
{
    drawStars();
    if (state == OVER && starTimer == 0) {
        visiblePlanes &= ~GX_PLANE_BG0;
        visiblePlanesSub &= ~GX_PLANE_BG0;
        if (won == true)
            drawStarFlight();
        return 1;
    }
    visiblePlanes |= GX_PLANE_BG0;
    visiblePlanesSub |= GX_PLANE_BG0;
    draw();
    return 1;
}

// The stars fly up with glitter behind them.
inline void MariosSlides::updateStars()
{
    starFlightTime++;
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        goalVelocities[i].y -= FX32(0.0625);
        goalPositions[i].x += goalVelocities[i].x;
        goalPositions[i].y += goalVelocities[i].y;
    }
    for (s32 i = 0; i < MAX_GLITTER; i++) {
        Glitter& dot = glitter[i];
        if (!dot.active)
            continue;
        dot.position.x += dot.velocity.x;
        dot.position.y += dot.velocity.y;
        fx32 slower = dot.velocity.length() * 7 / 8;
        if (dot.velocity.normalizeSafe())
            dot.velocity *= slower;
        if (++dot.timer >= GLITTER_FRAMES)
            dot.active = false;
    }
    for (s32 i = 0; i < SLIDE_COUNT; i++) {
        if (goals[i] == PLANT)
            continue;
        for (s32 j = 0; j < MAX_GLITTER; j++) {
            Glitter& dot = glitter[j];
            if (dot.active == true)
                continue;
            s16 angle = getRandomBelow(0x10000);
            fx32 distance = FX_Cos(getRandomBelow(0x4000));
            dot.position.x = FX_Mul(distance, FX_Mul(FX_Cos(angle), FX32(8)));
            dot.position.y = FX_Mul(distance, FX_Mul(FX_Sin(angle), FX32(8)));
            dot.position.x += goalPositions[i].x;
            dot.position.y += goalPositions[i].y;
            dot.velocity.x = FX_Mul(distance, FX_Mul(FX_Cos(angle), FX32(1)));
            dot.velocity.y = FX_Mul(distance, FX_Mul(FX_Sin(angle), FX32(1)));
            dot.velocity.y -= FX32(0.25);
            dot.active = true;
            dot.timer = 0;
            break;
        }
    }
}

s32 MariosSlides::onUpdate()
{
    switch (state) {
    case NEXT_ROUND:
        if (won == true)
            startLevel();
        else if (lost == true)
            startLevel();
        else
            startRound();
        state = PLAYING;
        // fall through
    case PLAYING: {
        updateArrows();
        updateLine();
        progress += hurries == true ? MAX_SPEED : speed;
        s32 pixels = progress / PROGRESS_PER_PIXEL;
        progress &= PROGRESS_PER_PIXEL - 1;
        if (roundTimer > 0 && --roundTimer == 0) {
            if (lost == true) {
                endTimer = END_FRAMES;
                state = ENDING;
            } else if (rounds < ROUNDS_PER_LEVEL) {
                state = NEXT_ROUND;
            } else {
                endTimer = END_FRAMES;
                state = ENDING;
                won = true;
            }
        }
        for (s32 i = 0; i < pixels && state == PLAYING; i++)
            moveMarios();
        if (bannerTimer > 0 && --bannerTimer <= 0) {
            removeBanners(Banner::LEVEL);
            showPauseHint();
        }
        setPoints(points);
        stars = points;
        break;
    }
    case ENDING:
        hurries = false;
        if (endTimer > 0)
            endTimer--;
        if (endTimer == 0) {
            hidePauseHint();
            if (won == true) {
                state = OVER;
                startEndSequence(EndSequence::CLEAR);
            } else {
                state = OVER;
                startEndSequence(EndSequence::GAME_OVER);
                starTimer = STAR_FRAMES;
                starFlightTime = 0;
            }
        }
        break;
    case OVER:
        if (starTimer > 0)
            starTimer--;
        if (starTimer < STAR_FRAMES - STAR_TOUCH_FRAMES) {
            if (Touch::isPressed(Touch::consoles[Touch::localConsoleID]))
                starTimer = 0;
        }
        if (won == true)
            updateStars();
        break;
    }
    return 1;
}

void MariosSlides::restart(s32 step)
{
    if (step == EndSequence::CLEAR) {
        if (score < MAX_LEVEL_SCORE)
            setScore(score + 1);
    } else {
        points = 0;
        setScore(0);
        setPoints(points);
        stars = points;
    }
    startLevel();
}

s32 MariosSlides::onCreate()
{
    draft = (u8 (*)[HEIGHT])Memory::allocate(DOTS_SIZE);
    lines = (u8 (*)[HEIGHT])Memory::allocate(DOTS_SIZE);
    bottom = BOTTOM_Y;
    lineColor = 2;
    Game::setFrameLength(1);

    G2_SetBG0Control(GX_BGCNT(0, 0, 12, 6, 1));
    G2_BG0Mosaic(false);
    G2_SetBG0Offset(0, 0);
    G2_SetBG0Priority(1);
    MIi_CpuClear16(0, G2_GetBG0CharPtr(), DRAWING_SIZE);
    G2S_SetBG0Control(GX_BGCNT(0, 0, 12, 6, 1));
    G2S_BG0Mosaic(false);
    G2S_SetBG0Offset(0, 0);
    G2S_SetBG0Priority(1);
    MIi_CpuClear16(0, G2S_GetBG0CharPtr(), DRAWING_SIZE);
    setupDrawing(true, 0, 2);

    G2_SetBG3Control(GX_BGCNT(0, 0, 14, 4, 0));
    G2_BG3Mosaic(false);
    G2_SetBG3Offset(0, 0);
    G2_SetBG3Priority(3);
    FS::loadFileLZ77(BG_TILE_FILE, G2_GetBG3CharPtr());
    loadPaletteFlushed(BG_PALETTE_FILE, GX_LoadBGPltt, GAME_BG_PALETTE_START, GAME_BG_PALETTE_SIZE);
    FS::loadFileLZ77(BG_SCREEN_FILE, G2_GetBG3ScrPtr());
    G2S_SetBG3Control(GX_BGCNT(0, 0, 14, 4, 0));
    G2S_BG3Mosaic(false);
    G2S_SetBG3Offset(0, 0);
    G2S_SetBG3Priority(3);
    FS::loadFileLZ77(BG_TILE_FILE, G2S_GetBG3CharPtr());
    loadPalette(BG_PALETTE_FILE, GXS_LoadBGPltt, GAME_BG_PALETTE_START, GAME_BG_PALETTE_SIZE);
    FS::loadFileLZ77(BG_SCREEN_FILE_SUB, G2S_GetBG3ScrPtr());
    G2_BlendNone();
    G2S_BlendNone();
    visiblePlanes |= GX_PLANE_BG0 | GX_PLANE_BG3;
    visiblePlanesSub |= GX_PLANE_BG0 | GX_PLANE_BG3;

    FS::loadFileLZ77(SPRITE_TILE_FILE, (void*)GX_VRAM_OBJ);
    FS::loadFileLZ77(SPRITE_TILE_FILE, (void*)GXS_VRAM_OBJ);
    void* palette = FS::loadExtFile(SPRITE_PALETTE_FILE);
    GX_LoadOBJPltt(palette, 0, GAME_SPRITE_PALETTE_SIZE);
    GXS_LoadOBJPltt(palette, 0, GAME_SPRITE_PALETTE_SIZE);
    FS::unloadFile(palette);

    level = 0;
    points = score * ROUNDS_PER_LEVEL;
    startLevel();
    return 1;
}

void MariosSlides::postDestroy(BaseReturnState state)
{
    if (state == STATE_SUCCESS) {
        Memory::deallocate(draft);
        Memory::deallocate(lines);
        OnePlayerGame::postDestroy(state);
    }
}

Object* MariosSlides::create()
{
    return new MariosSlides;
}

}
