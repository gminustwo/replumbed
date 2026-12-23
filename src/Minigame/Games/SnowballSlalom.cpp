// ov128
#include "Minigame/Games/SnowballSlalom.hpp"
#include "Game/Game.hpp"
#include "Math/Math.hpp"
#include "Math/Matrix.hpp"
#include "Minigame/Banner.hpp"
#include "Minigame/Display.hpp"
#include "Minigame/GameFiles.hpp"
#include "Minigame/Program.hpp"
#include "Minigame/Sound.hpp"
#include "Nitro/G3d.hpp"
#include "Nitro/Gx.hpp"
#include "System/FS.hpp"
#include "System/Touch.hpp"

namespace Minigame {

// The files of the game's archive
#define FILE_BG3_MAP 0xDF00
#define FILE_BG_TILES 0xDF01
#define FILE_BG_PALETTE 0xDF02
#define FILE_SPRITE_TILES 0xDF03
#define FILE_SPRITE_PALETTE 0xDF04
#define FILE_SNOWMAN_HEAD 0xDF05

#define SCREEN_GAP 80
#define LOWER_SCREEN_Y (192 + SCREEN_GAP)       // from the top of the upper screen
#define VIEW_HEIGHT (LOWER_SCREEN_Y + 192)
#define BALL_SCREEN_Y 400                       // where the ball stays on its way up

#define START_Y 5824
#define GOAL_Y 400
#define TIME_LIMIT 1200                         // frames
#define COUNTDOWN_FRAMES 241

#define SMALLEST_RADIUS FX32(4)
#define LARGEST_RADIUS FX32(55)
#define GROWTH_DISTANCE 128                     // the radius grows by a pixel on so many
#define MAX_SPEED FX32(8)
#define CRASH_SPEED FX32(0.5)                   // from here on the ball can be heard and loses snow
#define ROLL_SPEED 0x10                         // a slower ball doesn't turn
#define SOUND_DISTANCE FX32(48)

#define PARTICLE_SNOW_1 4                       // of the games' own file
#define PARTICLE_SNOW_2 5

#define ANIMATION_FRAMES 32

// The four tiles of a block; they are next to each other in the picture of 32 tiles.
#define TILE(number) (0xF000 | (number))
#define BLOCK(tile) { TILE(tile), TILE((tile) + 1), TILE((tile) + 32), TILE((tile) + 33) }

static const u16 blockTiles[SnowballSlalom::BLOCK_COUNT][4] = {
    { TILE(0x200), TILE(0x200), TILE(0x200), TILE(0x200) },
    BLOCK(0x3C0),
    BLOCK(0x3C3), BLOCK(0x363), BLOCK(0x366), BLOCK(0x303), BLOCK(0x306),
    BLOCK(0x3CC), BLOCK(0x369), BLOCK(0x36C), BLOCK(0x309), BLOCK(0x30C),
    BLOCK(0x3C6),
    BLOCK(0x38E), BLOCK(0x30F), BLOCK(0x312),
    BLOCK(0x3D2),
    BLOCK(0x3D5), BLOCK(0x375), BLOCK(0x378), BLOCK(0x315), BLOCK(0x318),
    BLOCK(0x3DE), BLOCK(0x37B), BLOCK(0x37E), BLOCK(0x31B), BLOCK(0x31E),
    { TILE(0x3D5), TILE(0x38F), TILE(0x3F5), TILE(0x3AF) },
    { TILE(0x38E), TILE(0x3DF), TILE(0x3AE), TILE(0x3FF) },
    BLOCK(0x240), BLOCK(0x243), BLOCK(0x2A0), BLOCK(0x2A3)
};

SnowballSlalom::~SnowballSlalom()
{
}

void SnowballSlalom::drawPowder()
{
    for (s32 i = 0; i < MAX_POWDER; i++) {
        if (powder[i].active) {
            drawSpriteOnBoth(snowPictures[powder[i].size], powder[i].position.x >> 12,
                             ((powder[i].position.y - powder[i].position.z - scroll.y) >> 12) - LOWER_SCREEN_Y, -1, 0, NULL);
        }
    }
}

// When one of them goes, those behind it stand still for a frame.
void SnowballSlalom::updatePowder()
{
    for (s32 i = 0; i < MAX_POWDER; i++) {
        if (!powder[i].active)
            continue;
        if (powder[i].timer > 0) {
            powder[i].timer--;
            if (powder[i].timer <= 0) {
                powder[i].active = false;
                return;
            }
        }
        powder[i].velocity.z -= 0x200;
        powder[i].position += powder[i].velocity;
        if (powder[i].velocity.z < 0 && powder[i].position.z < 0) {
            powder[i].active = false;
            return;
        }
    }
}

void SnowballSlalom::clearPowder()
{
    for (s32 i = 0; i < MAX_POWDER; i++) {
        powder[i].position.x = 0;
        powder[i].position.y = 0;
        powder[i].position.z = 0;
        powder[i].velocity.x = 0;
        powder[i].velocity.y = 0;
        powder[i].velocity.z = 0;
        powder[i].timer = 0;
        powder[i].active = false;
        powder[i].size = 0;
    }
}

// Whether a point of a block with an edge is in the wall, or whatever is there. x, y: from the block's top left corner.
static inline bool isBehindEdge(s32 block, s32 x, s32 y)
{
    switch (block) {
    case SnowballSlalom::LEFT_EDGE:
        return x < 8;
    case SnowballSlalom::LEFT_EDGE_IN_1:
        return x + y < 24;
    case SnowballSlalom::LEFT_EDGE_IN_2:
        return x + y < 8;
    case SnowballSlalom::LEFT_EDGE_OUT_1:
        return x - y < 8;
    case SnowballSlalom::LEFT_EDGE_OUT_2:
        return x - y < -8;
    case SnowballSlalom::RIGHT_EDGE:
        return x >= 8;
    case SnowballSlalom::RIGHT_EDGE_IN_1:
        return x - y >= 8;
    case SnowballSlalom::RIGHT_EDGE_IN_2:
        return x - y >= -8;
    case SnowballSlalom::RIGHT_EDGE_OUT_1:
        return x + y >= 24;
    case SnowballSlalom::RIGHT_EDGE_OUT_2:
        return x + y >= 8;
    default:
        return false;
    }
}

bool SnowballSlalom::isHole(Vec2 point)
{
    if (point.x < 0 || point.x >= FX32(COURSE_WIDTH * BLOCK_SIZE))
        return true;
    if (point.y < 0 || point.y >= length * FX32(BLOCK_SIZE) || point.y >= scroll.y + FX32(VIEW_HEIGHT))
        return false;

    s32 x = point.x >> 12;
    s32 y = point.y >> 12;
    s32 block = getBlock(x / BLOCK_SIZE, y / BLOCK_SIZE);
    switch (block) {
    case HOLE:
        return true;
    case GOAL_LINE_LEFT_HOLE_EDGE:
        block = LEFT_HOLE_EDGE;
        break;
    case GOAL_LINE_RIGHT_HOLE_EDGE:
        block = RIGHT_HOLE_EDGE;
        break;
    }
    return isBehindEdge(block - LEFT_HOLE_EDGE + LEFT_EDGE, x % BLOCK_SIZE, y % BLOCK_SIZE);
}

bool SnowballSlalom::hitsObstacle(Vec2 point)
{
    for (s32 i = 0; i < MAX_OBSTACLES; i++) {
        if (obstacleActive[i] != true)
            continue;
        if (point.x >= obstacles[i].x + FX32(16) || point.x < obstacles[i].x - FX32(16)
            || point.y >= obstacles[i].y + FX32(8) || point.y < obstacles[i].y - FX32(8))
            continue;
        fx32 x = obstacles[i].x - point.x;
        fx32 y = obstacles[i].y - point.y;
        if (FX_Mul(x, x) + FX_Mul(y, y) / 4 <= FX32(16 * 16)) {
            obstacleHit[i] = true;
            if (obstacleKinds[i] == PENGUIN) {
                hitPenguin = true;
                penguinPosition.x = obstacles[i].x;
                penguinPosition.y = obstacles[i].y;
            }
            return true;
        }
    }
    return false;
}

bool SnowballSlalom::isWall(Vec2 point)
{
    if (point.y < -FX32(32) || point.y >= length * FX32(BLOCK_SIZE) || point.y >= scroll.y + FX32(VIEW_HEIGHT))
        return true;
    if (point.x < 0 || point.x >= FX32(COURSE_WIDTH * BLOCK_SIZE))
        return true;

    s32 x = point.x >> 12;
    s32 y = point.y >> 12;
    s32 block = getBlock(x / BLOCK_SIZE, point.y < 0 ? 0 : y / BLOCK_SIZE);
    switch (block) {
    case WALL:
        return true;
    case GOAL_LINE_LEFT_EDGE:
        block = LEFT_EDGE;
        break;
    case GOAL_LINE_RIGHT_EDGE:
        block = RIGHT_EDGE;
        break;
    }
    return isBehindEdge(block, x % BLOCK_SIZE, y & (BLOCK_SIZE - 1));
}

inline s16 getCrumbValue(fx32 least, fx32 growth, s32 tenths) { return least + growth * tenths / 10 / 60; }

// The larger the ball, the more there is of the snow.
inline void SnowballSlalom::crumble(fx32 x, fx32 y, fx32 size)
{
    Vec3 place(x - FX32(128), scroll.y - y + FX32(LOWER_SCREEN_Y), size);
    u32 emitterID1 = Particle::Handler::runEmitter(0, PARTICLE_SNOW_1, place, NULL, NULL, NULL, NULL);
    u32 emitterID2 = Particle::Handler::runEmitter(0, PARTICLE_SNOW_2, place, NULL, NULL, NULL, NULL);

    fx32 growth = size - SMALLEST_RADIUS;
    SPLEmitter* emitter = Particle::Handler::getSPLEmitter(emitterID1);
    if (emitter != NULL) {
        emitter->radius = getCrumbValue(FX32(3), growth, 110);
        emitter->initVelocityPosition = getCrumbValue(FX32(1.2), growth, 36);
        emitter->initVelocityAxis = getCrumbValue(FX32(1.4), growth, 26);
        emitter->baseScale = getCrumbValue(FX32(0.4), growth, 8);
    }
    emitter = Particle::Handler::getSPLEmitter(emitterID2);
    if (emitter != NULL) {
        emitter->initVelocityPosition = getCrumbValue(FX32(1.8), growth, 62);
        emitter->baseScale = getCrumbValue(FX32(1.5), growth, 45);
    }
}

// Away from whatever the rim has touched.
inline void SnowballSlalom::bounce()
{
    Vec2 normal(0, 0);
    for (s32 i = 0; i < RIM_POINTS; i++) {
        if (touched[i] == true) {
            Vec2 direction(0, FX32(1));
            direction.applyRot(i * 0x10000 / RIM_POINTS);
            normal -= direction;
        }
    }
    if (normal.x == 0 && normal.y == 0)
        return;

    normal.normalizeSafe();
    fx32 speed = FX_Mul(velocity.x, normal.x) + FX_Mul(velocity.y, normal.y);
    if (hitObstacle == true) {
        fx32 change = FX_Mul(speed, FX32(1.5));
        velocity.x -= FX_Mul(change, normal.x);
        velocity.y -= FX_Mul(change, normal.y);
        fx32 factor = FX_Sin(Math::atan2(velocity.y, velocity.x));      // < 0 on the way up: then most of it is gone
        velocity.x = velocity.x / 8 + FX_Mul(velocity.x, factor) / 4;
        velocity.y = velocity.y / 8 + FX_Mul(velocity.y, factor) / 4;
    } else {
        fx32 change = FX_Mul(speed, FX32(1.125));
        velocity.x -= FX_Mul(change, normal.x);
        velocity.y -= FX_Mul(change, normal.y);
    }
}

void SnowballSlalom::collide()
{
    bool hitWall = false;
    for (s32 i = 0; i < RIM_POINTS; i++) {
        blocked[i] = false;
        touched[i] = false;
        overHole[i] = false;
    }
    hitObstacle = false;
    bool aboveHole = isHole(position);

    // Moves it back bit by bit until nothing is in the way.
    Vec2 hit;
    for (s32 tries = 0; tries <= 32; tries++) {
        bool anyBlocked = false;
        s16 angle = 0;
        for (s32 i = 0; i < RIM_POINTS; i++) {
            blocked[i] = false;
            Vec2 rim(0, radius);
            rim.applyRot(angle);
            rim.x += position.x;
            rim.y += position.y;
            if (isWall(rim)) {
                blocked[i] = true;
                touched[i] = true;
                anyBlocked = true;
                if (velocity.length() >= CRASH_SPEED)
                    hitWall = true;
                hit.x = rim.x;
                hit.y = rim.y;
            } else if (hitsObstacle(rim)) {
                blocked[i] = true;
                touched[i] = true;
                hitObstacle = true;
                anyBlocked = true;
                hit.x = rim.x;
                hit.y = rim.y;
            }
            overHole[i] = isHole(rim);
            angle += 0x10000 / RIM_POINTS;
        }

        Vec2 push(0, 0);
        angle = 0;
        if (anyBlocked) {
            for (s32 i = 0; i < RIM_POINTS; i++) {
                if (blocked[i] == true) {
                    Vec2 direction(0, CRASH_SPEED);
                    direction.applyRot(angle);
                    push.x += direction.x;
                    push.y += direction.y;
                }
                angle += 0x10000 / RIM_POINTS;
            }
            push.normalizeSafe();
            if (velocity.length() < CRASH_SPEED)
                push *= velocity.length();
            else
                push *= CRASH_SPEED;
            position -= push;
        } else if (aboveHole == true) {
            bool allOverHole = true;
            for (s32 i = 0; i < RIM_POINTS; i++) {
                if (overHole[i] != true)
                    allOverHole = false;
                if (overHole[i] == true) {
                    Vec2 direction(0, FX32(1));
                    direction.applyRot(angle);
                    push.x += direction.x;
                    push.y += direction.y;
                }
                angle += 0x10000 / RIM_POINTS;
            }
            push.normalizeSafe();
            velocity.x += push.x;
            velocity.y += push.y;
            if (allOverHole == true)
                fellIntoHole = true;
        }
        if (!anyBlocked)
            break;
    }

    if (hitObstacle == true) {
        fx32 speed = velocity.length();
        radius = Math::atLeast(radius - speed, SMALLEST_RADIUS);
        if (speed >= CRASH_SPEED) {
            crumble(hit.x, hit.y, radius);
            if (state == ROLL) {
                Sound::playSFXAt(Sound::SFX_MGM_SB_CRASH, hit.x);
                if (hitPenguin == true) {
                    Sound::playSFXAt(Sound::SFX_MGM_SB_PENGUIN, penguinPosition.x);
                    hitPenguin = false;
                }
            }
        }
    } else if (hitWall == true && state == ROLL)
        Sound::playSFXAt(Sound::SFX_MGM_SB_COL, hit.x);

    hitPenguin = false;
    bounce();
}

// The camera is far away and has a narrow view, so that a unit is a pixel of the screen.
void SnowballSlalom::updateMatrix()
{
    fx32 distance = FX_Div(FX32(192), FX_Sin(0x400));
    camera.target.x = 0;
    camera.target.y = !onLowerScreen ? FX32(208) : -FX32(96);
    camera.target.z = 0;
    camera.position.x = 0;
    camera.position.y = 0;
    camera.position.z = distance;
    camera.halfFieldOfView = 0x200;
    camera.apply();

    Vec3 place(position.x - FX32(128), scroll.y - position.y + FX32(LOWER_SCREEN_Y), 0);
    MTX::setTranslation(Game::modelMatrix, place.x, place.y, place.z);
    MTX::rotateZ(Game::modelMatrix, rotation.z);
    MTX::rotateX(Game::modelMatrix, rotation.x);
    MTX::rotateY(Game::modelMatrix, rotation.y);
    model.matrix = Game::modelMatrix;
}

void SnowballSlalom::drawCourse()
{
    s32 row = (scroll.y >> 12) / BLOCK_SIZE - 2;
    if (row < 0)
        row = 0;
    for (s32 i = 0; i < 16; i++)
        drawRow(row++, true);

    row = ((scroll.y >> 12) + LOWER_SCREEN_Y) / BLOCK_SIZE - 2;
    for (s32 i = 0; i < 16; i++) {
        if (row >= length)
            return;
        drawRow(row++, false);
    }
}

static inline void drawBlock(u16* map, s32 block)
{
    MIi_CpuClear16(blockTiles[block][0], &map[0], sizeof(u16));
    MIi_CpuClear16(blockTiles[block][1], &map[1], sizeof(u16));
    MIi_CpuClear16(blockTiles[block][2], &map[32], sizeof(u16));
    MIi_CpuClear16(blockTiles[block][3], &map[33], sizeof(u16));
}

void SnowballSlalom::drawRow(s32 row, s32 upper)
{
    s32 offset = upper == true ? 0 : 32 * 32;           // the map's second screen
    offset += (row & 15) * 2 * 32;
    for (s32 x = 0; x < COURSE_WIDTH; x++) {
        drawBlock((u16*)G2_GetBG2ScrPtr() + offset + x * 2, getBlock(x, row));
        drawBlock((u16*)G2S_GetBG2ScrPtr() + offset + x * 2, getBlock(x, row));
    }
}

inline void SnowballSlalom::placeObstacle(s32 x, s32 row)
{
    getBlock(x, row) = OBSTACLE;
    for (s32 i = 0; i < MAX_OBSTACLES; i++) {
        if (!obstacleActive[i]) {
            obstacles[i].x = FX32(x * BLOCK_SIZE + BLOCK_SIZE / 2);
            obstacles[i].y = FX32(row * BLOCK_SIZE + BLOCK_SIZE / 2);
            obstacleActive[i] = true;
            if (row < length / 2)
                obstacleKinds[i] = PENGUIN;
            break;
        }
    }
}

// From the start up. The snow is between the blocks left and right, which have the edges.
void SnowballSlalom::buildCourse()
{
    for (s32 i = 0; i < MAX_OBSTACLES; i++) {
        obstacleActive[i] = false;
        obstacleKinds[i] = ROCK;
        obstacleHit[i] = false;
    }
    for (s32 i = 0; i < MAX_DECORATIONS; i++)
        decorationActive[i] = false;
    goalX = 0;

    s32 left = 2;
    s32 right = 13;
    s32 leftTurn = STRAIGHT;
    s32 rightTurn = STRAIGHT;
    s32 obstacleTimer = 18;                             // rows without one
    for (s32 row = length - 1; row >= 0; row--) {
        s32 lastLeftTurn = leftTurn;
        s32 lastRightTurn = rightTurn;
        leftTurn = getRandomBelow(3);
        rightTurn = getRandomBelow(3);
        if (row >= length - 8 || row <= goalY / BLOCK_SIZE) {
            leftTurn = STRAIGHT;
            rightTurn = STRAIGHT;
        } else {
            s32 width = right - left;
            if (width <= 10) {
                if (leftTurn == IN)
                    leftTurn = STRAIGHT;
                if (rightTurn == IN)
                    rightTurn = STRAIGHT;
            } else if (width == 11 && leftTurn == IN && rightTurn == IN) {
                leftTurn = STRAIGHT;
                rightTurn = STRAIGHT;
            } else if (width >= 13) {
                if (leftTurn == OUT)
                    leftTurn = STRAIGHT;
                if (rightTurn == OUT)
                    rightTurn = STRAIGHT;
            } else if (width == 12 && leftTurn == OUT && rightTurn == OUT) {
                leftTurn = STRAIGHT;
                rightTurn = STRAIGHT;
            }
        }

        // No side goes in and out without a straight row in between, nor too far.
        if (leftTurn == IN) {
            if (lastLeftTurn == OUT)
                leftTurn = STRAIGHT;
            else if (left >= 7) {
                if (lastLeftTurn == STRAIGHT) {
                    leftTurn = OUT;
                    left--;
                } else
                    leftTurn = STRAIGHT;
            }
        } else if (leftTurn == OUT) {
            if (lastLeftTurn == IN)
                leftTurn = STRAIGHT;
            else if (left < 1)
                leftTurn = lastLeftTurn == STRAIGHT ? IN : STRAIGHT;
            else
                left--;
        }
        if (rightTurn == IN) {
            if (lastRightTurn == OUT)
                rightTurn = STRAIGHT;
            else if (right <= 9) {
                if (lastRightTurn == STRAIGHT) {
                    rightTurn = OUT;
                    right++;
                } else
                    rightTurn = STRAIGHT;
            }
        } else if (rightTurn == OUT) {
            if (lastRightTurn == IN)
                rightTurn = STRAIGHT;
            else if (right >= 15)
                rightTurn = lastRightTurn == STRAIGHT ? IN : STRAIGHT;
            else
                right++;
        }

        for (s32 x = 0; x < left; x++)
            getBlock(x, row) = WALL;
        switch (leftTurn) {
        case STRAIGHT:
            getBlock(left, row) = LEFT_EDGE;
            getBlock(left + 1, row) = SNOW;
            break;
        case IN:
            getBlock(left, row) = LEFT_EDGE_IN_1;
            getBlock(left + 1, row) = LEFT_EDGE_IN_2;
            break;
        case OUT:
            getBlock(left, row) = LEFT_EDGE_OUT_1;
            getBlock(left + 1, row) = LEFT_EDGE_OUT_2;
            break;
        }
        for (s32 x = left + 2; x < right - 1; x++)
            getBlock(x, row) = SNOW;
        switch (rightTurn) {
        case STRAIGHT:
            getBlock(right - 1, row) = SNOW;
            getBlock(right, row) = RIGHT_EDGE;
            break;
        case IN:
            getBlock(right - 1, row) = RIGHT_EDGE_IN_1;
            getBlock(right, row) = RIGHT_EDGE_IN_2;
            break;
        case OUT:
            getBlock(right - 1, row) = RIGHT_EDGE_OUT_1;
            getBlock(right, row) = RIGHT_EDGE_OUT_2;
            break;
        }
        for (s32 x = right + 1; x < COURSE_WIDTH; x++)
            getBlock(x, row) = WALL;
        if (leftTurn == IN)
            left++;
        if (rightTurn == IN)
            right--;

        if (row == goalY / BLOCK_SIZE - 1)
            goalX = FX32((left + right + 1) * BLOCK_SIZE / 2);

        if (row > goalY / BLOCK_SIZE + 17) {
            if (obstacleTimer > 0)
                obstacleTimer--;
            else {
                s32 width = right - left;
                if (width >= 13) {
                    if (getRandomBelow(16) == 0) {
                        obstacleTimer = 16;
                        placeObstacle(left + 2 + getRandomBelow(width - 3), row);
                    }
                } else if (width >= 10) {               // so narrow that it stands at a side
                    if (getRandomBelow(16) == 0) {
                        obstacleTimer = 16;
                        placeObstacle(getRandomBelow(2) == 0 ? left + 2 : right - 2, row);
                    }
                }
            }
        }
    }

    for (s32 row = goalY / BLOCK_SIZE - 1; row <= goalY / BLOCK_SIZE; row++) {
        for (s32 x = 0; x < COURSE_WIDTH; x++) {
            u16& block = getBlock(x, row);
            switch (block) {
            case SNOW:
                block = GOAL_LINE;
                break;
            case LEFT_EDGE:
                block = GOAL_LINE_LEFT_EDGE;
                break;
            case RIGHT_EDGE:
                block = GOAL_LINE_RIGHT_EDGE;
                break;
            }
        }
    }

    s32 decorationCount = 0;
    for (s32 row = length - 1; row >= 0; row--) {
        for (s32 x = 0; x < COURSE_WIDTH; x++) {
            if (getBlock(x, row) != WALL)
                continue;
            s32 choice = getRandomBelow(16);
            if (choice < 4)
                getBlock(x, row) = WALL_PATTERN + choice;
            else if (choice == 4 && decorationCount < MAX_DECORATIONS) {
                decorations[decorationCount].x = FX32(x * BLOCK_SIZE + BLOCK_SIZE / 2);
                decorations[decorationCount].y = FX32(row * BLOCK_SIZE + BLOCK_SIZE / 2);
                decorationActive[decorationCount] = true;
                decorationKinds[decorationCount] = getRandomBelow(DECORATION_KIND_COUNT);
                decorationCount++;
            }
        }
    }
}

// The backgrounds of the main and the other engine. The upper screen's half of BG2 is the left one, x 0.
static inline void setBGOffsets(s32 x, s32 y, s32 subX, s32 subY)
{
    setBG2Offset(x, y);
    setBG3Offset(0, y);
    setSubBG2Offset(subX, subY);
    setSubBG3Offset(0, subY);
    G2_SetBG2Offset(x, y);
    G2_SetBG3Offset(0, y);
    G2S_SetBG2Offset(subX, subY);
    G2S_SetBG3Offset(0, subY);
}

void SnowballSlalom::reset()
{
    startY = START_Y;
    goalY = GOAL_Y;
    length = COURSE_LENGTH;
    timeLeft = TIME_LIMIT;
    GX_SetDispSelect(false);
    onLowerScreen = true;
    setScreenGap(SCREEN_GAP);

    position.x = FX32(128);
    position.y = FX32(startY);
    soundPosition.x = position.x;
    soundPosition.y = position.y;
    scroll.x = 0;
    scroll.y = position.y - FX32(BALL_SCREEN_Y);
    setBGOffsets(256, scroll.y >> 12, 0, (scroll.y >> 12) + LOWER_SCREEN_Y);    // y is the wrong way round, for a frame
    lastPosition.x = position.x;
    lastPosition.y = position.y;
    start.x = lastPosition.x;
    start.y = lastPosition.y;
    velocity.x = 0;
    velocity.y = 0;
    radius = SMALLEST_RADIUS;
    rotation.x = 0;
    rotation.y = 0;
    rotation.z = 0;
    lastRotation.x = 0;
    lastRotation.y = 0;
    lastRotation.z = 0;

    static const Vec3 zenith(0, FX32(1), 0);
    up.x = zenith.x;
    up.y = zenith.y;
    up.z = zenith.z;
    up.normalize();
    orientation = identityQuaternion;
    setRotationBetween(&orientation, zenith, up);
    orientation.normalize();
    updateMatrix();

    for (s32 i = 0; i < RIM_POINTS; i++) {
        blocked[i] = false;
        touched[i] = false;
        overHole[i] = false;
    }
    time = 0;
    hitObstacle = false;
    fellIntoHole = false;
    state = COUNTDOWN;
    rolledBack = 0;
    lost = false;
    startFlakes();
    clearPowder();
    countdown = COUNTDOWN_FRAMES;
    endTimer = 0;
    animationTimer = 0;
    hitPenguin = false;
    timeShownTimer = 0;
}

inline void SnowballSlalom::drawObstacles()
{
    for (s32 i = 0; i < MAX_OBSTACLES; i++) {
        if (obstacleActive[i] != true || obstacles[i].y < scroll.y - FX32(32)
            || obstacles[i].y >= scroll.y + FX32(416) + FX32(getScreenGap()))
            continue;
        s32 x = (obstacles[i].x - scroll.x) >> 12;
        s32 y = ((obstacles[i].y - scroll.y) >> 12) - LOWER_SCREEN_Y;
        if (obstacleKinds[i] == PENGUIN) {
            s32 frame = animationTimer / 4 & 7;
            if (obstacleHit[i] == true)
                frame += 8;
            drawPictureOnBoth(penguinPictures[frame], x, y, -1, -1);
        } else
            drawPictureOnBoth(rockPicture, x, y, -1, 2);
    }
}

inline void SnowballSlalom::drawDecorations()
{
    for (s32 i = 0; i < MAX_DECORATIONS; i++) {
        if (decorationActive[i] != true || decorations[i].y < scroll.y - FX32(64)
            || decorations[i].y >= scroll.y + FX32(448) + FX32(getScreenGap()))
            continue;
        s32 x = (decorations[i].x - scroll.x) >> 12;
        s32 y = ((decorations[i].y - scroll.y) >> 12) - LOWER_SCREEN_Y;
        switch (decorationKinds[i]) {
        case TREE:
        case TREE + 1:
        case TREE + 2:
            drawPictureOnBoth(treePicture, x, y, -1, 1);
            break;
        case SNOWMAN:                                   // each side waves with the other hand
            drawPictureOnBoth(snowmanPictures[decorations[i].x < FX32(128) ? 1 : 0], x, y, -1, 1);
            break;
        }
    }
}

// Comes down to the lower screen when ten seconds are left.
inline void SnowballSlalom::drawTimeLeft()
{
    s32 seconds = timeLeft / 60;
    s32 hundredths = timeLeft % 60 * 100 / 60;
    s32 y;
    if (timeLeft < 600)
        y = 12;
    else if (timeLeft >= 630)
        y = 12 - LOWER_SCREEN_Y;
    else
        y = 12 + (600 - timeLeft) * LOWER_SCREEN_Y / 30;
    drawNumber(132, y, seconds, ON_BOTH, -1, RIGHT_ALIGNED, 0);
    drawNumber(156, y, hundredths / 10, ON_BOTH, -1, RIGHT_ALIGNED, 0);
    s32 digit = hundredths % 10;                        // 60 frames never give some of them; others take their place
    if (digit == 5 || digit == 0)
        drawNumber(172, y, digit, ON_BOTH, -1, RIGHT_ALIGNED, 0);
    else
        drawNumber(172, y, digit + 1, ON_BOTH, -1, RIGHT_ALIGNED, 0);
    drawSpriteOnBoth(pictures[TIME], 92, y, NULL);
    drawSpriteOnBoth(pictures[SECOND], 144, y, NULL);
}

s32 SnowballSlalom::onRender()
{
    animationTimer++;
    if (animationTimer >= ANIMATION_FRAMES)
        animationTimer = 0;

    drawPictureOnBoth(ballMarkerPicture, 240, ((position.y >> 12) - goalY) * 124 / (startY - goalY) + 34, -1, 0);
    drawPictureOnBoth(courseBarPicture, 240, 96, -1, 0);

    Vec3 light(0, 0, -0xFF8);
    light.applyRotYZ(-0x2000);
    NNS_G3dGlbLightVector(0, light.x, light.y, light.z);
    NNS_G3dGlbLightColor(0, 0x7FFF);
    VecFx32 scale;
    scale.x = radius / 2 + radius * 4;
    scale.y = scale.x;
    scale.z = scale.x;
    if (radius > 0)
        model.draw(&scale);

    drawCourse();
    drawObstacles();
    drawDecorations();
    drawPictureOnBoth(boardPicture, (start.x - scroll.x) >> 12, ((start.y - scroll.y) >> 12) - LOWER_SCREEN_Y, -1, 2);

    if (countdown <= 240 && countdown > 60) {
        s32 number = countdown / 60;
        if (number >= 4)
            number = 3;
        drawLargeNumber(128, 96, number, ON_BOTH, -1, FX32(0.5), 0);
    } else if (state == ROLL || state == GOAL || (state == ROLL_ON && timeShownTimer > 0)
               || (state == TIME_UP && endTimer <= 60))
        drawTimeLeft();

    drawFlakes();
    drawPowder();
    return 1;
}

inline void SnowballSlalom::setSpeed(fx32 speed)
{
    if (velocity.normalizeSafe())
        velocity *= speed;
}

inline void SnowballSlalom::followBall(fx32 lastScrollY)
{
    fx32 lowest = length * FX32(BLOCK_SIZE) - FX32(VIEW_HEIGHT);
    scroll.y = position.y - FX32(BALL_SCREEN_Y);
    if (scroll.y > lastScrollY)
        scroll.y = lastScrollY;
    if (scroll.y < 0)
        scroll.y = 0;
    if (scroll.y >= lowest)
        scroll.y = lowest;
}

inline void SnowballSlalom::updateCountdown()
{
    countdown--;
    if (countdown == 60) {
        state = ROLL;
        showBanner(Banner::START, 128, 96, ON_LOWER, -1, Banner::USUAL_MOTION);
        Sound::playSFX(Sound::SFX_SYS_START_COUNT_0);
    } else if (countdown == 120 || countdown == 180 || countdown == 240)
        Sound::playSFX(Sound::SFX_SYS_START_COUNT_1);
}

// The stylus pushes the ball, and four times as much to the sides of where it rolls.
inline void SnowballSlalom::steer()
{
    const Touch::State& touch = Touch::consoles[Touch::localConsoleID];
    if (Touch::isPressed(touch)) {
        stylus.x = touch.x;
        stylus.y = touch.y;
    } else if (touch.down) {
        Vec2 push(FX32(touch.x - stylus.x) / 296, FX32(touch.y - stylus.y) / 296);
        stylus.x = touch.x;
        stylus.y = touch.y;
        if (push.length() >= FX32(0.25)) {              // it can't be that fast
            push.x = 0;
            push.y = 0;
        }
        s16 direction = Math::atan2(velocity.y, velocity.x);
        push.applyRot(-direction);
        push.y *= 4;
        push.applyRot(direction);

        // It can brake the ball, but not push it back down.
        if (velocity.y >= 0 && push.y > 0)
            push.y = 0;
        if (push.y > 0 && push.y >= -velocity.y) {
            velocity.y = 0;
            push.y = 0;
        }
        velocity.x += push.x;
        velocity.y += push.y;
    }
}

inline void SnowballSlalom::growSnowball()
{
    if (position.y >= lastPosition.y)
        rolledBack += position.y - lastPosition.y;
    else if (rolledBack > 0) {
        rolledBack += position.y - lastPosition.y;
        if (rolledBack < 0) {
            radius += -rolledBack / GROWTH_DISTANCE;
            rolledBack = 0;
        }
    } else
        radius += (lastPosition.y - position.y) / GROWTH_DISTANCE;
    if (radius >= LARGEST_RADIUS)
        radius = LARGEST_RADIUS;
}

inline void SnowballSlalom::playRollSound()
{
    if (position.sub(soundPosition).length() < SOUND_DISTANCE)
        return;
    soundPosition.x = position.x;
    soundPosition.y = position.y;
    if (radius < FX32(16))
        Sound::playSFXAt(Sound::SFX_MGM_SB_SMALL, position.x);
    else if (radius < FX32(32))
        Sound::playSFXAt(Sound::SFX_MGM_SB_MEDIUM, position.x);
    else
        Sound::playSFXAt(Sound::SFX_MGM_SB_LARGE, position.x);
}

// Every second, in the last ten twice as often, in the last three four times.
inline void SnowballSlalom::countTime()
{
    timeLeft--;
    time++;
    if (timeLeft % 60 == 0 || (timeLeft < 600 && timeLeft % 30 == 0) || (timeLeft < 180 && timeLeft % 15 == 0))
        Sound::playSFX(Sound::SFX_SYS_START_COUNT_1);
}

inline void SnowballSlalom::updateRoll(fx32 lastScrollY)
{
    if (countdown > 0) {
        countdown--;
        if (countdown == 0)
            removeBanners(Banner::START);
    }

    steer();
    if ((velocity.x != 0 || velocity.y != 0) && velocity.length() >= MAX_SPEED)
        setSpeed(MAX_SPEED);
    collide();
    position.x += velocity.x;
    position.y += velocity.y;
    growSnowball();
    playRollSound();
    followBall(lastScrollY);

    if (velocity.length() >= ROLL_SPEED) {
        rotation.x += velocity.length() * 10000 / radius;
        s16 direction = Math::atan2(velocity.x, velocity.y);
        Math::stepFx<s16>(rotation.z, direction, velocity.length() / 16);
    }

    if (fellIntoHole == true || timeLeft <= 0) {
        lost = true;
        state = TIME_UP;
        return;
    }
    countTime();
    if (position.y - radius < FX32(goalY) + FX32(16)) {
        setPoints(time);
        state = GOAL;
        Sound::playGameSFX(Sound::SFX_MGH_SB_GOAL);
    }
}

// Behind the goal it rolls up to the end by itself.
inline void SnowballSlalom::updateRollOn(fx32 lastScrollY)
{
    hidePauseHint();
    if (timeShownTimer > 0)
        timeShownTimer--;
    if (Touch::isPressed(Touch::consoles[Touch::localConsoleID]))
        timeShownTimer = 0;

    collide();
    if (velocity.x != 0 || velocity.y != 0) {
        fx32 speed = velocity.length();
        if (position.y < FX32(192))
            speed -= 0x80;
        if (speed < 0) {
            velocity.x = 0;
            velocity.y = 0;
        } else
            setSpeed(speed);
    }
    position.x += velocity.x;
    position.y += velocity.y;
    onLowerScreen = position.y >= FX32(232);
    if (velocity.length() >= ROLL_SPEED) {
        rotation.x += velocity.length() * 10000 / radius;
        rotation.z = Math::atan2(velocity.x, velocity.y);
    }
    followBall(lastScrollY);
}

// The ball spins faster and faster on the spot, then it melts and bursts.
inline void SnowballSlalom::updateTimeUp()
{
    if (endTimer < 60) {
        if (velocity.x != 0 || velocity.y != 0) {
            fx32 speed = velocity.length() + FX32(0.0625);
            if (speed >= MAX_SPEED)
                speed = MAX_SPEED;
            setSpeed(speed);
        }
        endTimer++;
    } else if (endTimer == 60) {
        if (radius > 0) {
            radius -= FX32(1);
            if (radius <= 0) {
                radius = 0;
                crumble(position.x, position.y, FX32(32));
                Sound::playSFXAt(Sound::SFX_MGM_SB_OVER, position.x);
                endTimer++;
            }
        }
    } else {
        endTimer++;
        if (endTimer >= 90) {
            EndSequence::setNextBanner(Banner::TIMES_UP);
            startEndSequence(EndSequence::SHORT_GAME_OVER);
            state = DONE;
        }
    }
    if (velocity.length() >= ROLL_SPEED) {
        rotation.x += velocity.length() * 10000 / radius;
        rotation.z = Math::atan2(velocity.x, velocity.y);
    }
}

s32 SnowballSlalom::onUpdate()
{
    showPauseHint();
    lastRotation.x = rotation.x;
    lastRotation.y = rotation.y;
    lastRotation.z = rotation.z;
    lastPosition.x = position.x;
    lastPosition.y = position.y;
    fx32 lastScrollY = scroll.y;

    switch (state) {
    case COUNTDOWN:
        updateCountdown();
        break;
    case ROLL:
        updateRoll(lastScrollY);
        break;
    case GOAL:
        endTimer++;
        if (endTimer >= 60) {
            EndSequence::setNextBanner(Banner::GOAL);
            startEndSequence(EndSequence::CLEAR_ALL);
            timeShownTimer = 180;
            state = ROLL_ON;
        }
        // fall through
    case ROLL_ON:
        updateRollOn(lastScrollY);
        break;
    case TIME_UP:
        updateTimeUp();
        break;
    case DONE:
        hidePauseHint();
        break;
    }

    updateFlakes();
    updatePowder();
    updateMatrix();
    return 1;
}

bool SnowballSlalom::commitFrame()
{
    if (!isPaused()) {
        s32 y = scroll.y >> 12;
        GX_SetDispSelect(!onLowerScreen);
        if (!onLowerScreen)
            setBGOffsets(0, y, 256, y + LOWER_SCREEN_Y);
        else
            setBGOffsets(256, y + LOWER_SCREEN_Y, 0, y);
    }
    return OnePlayerGame3D::commitFrame();
}

bool SnowballSlalom::onVBlank()
{
    return OnePlayerGame3D::onVBlank();
}

bool SnowballSlalom::beginFrame()
{
    return OnePlayerGame3D::beginFrame();
}

s32 SnowballSlalom::onDestroy()
{
    if (modelData != NULL)
        modelFile.release();
    return 1;
}

void SnowballSlalom::restart(s32 step)
{
    setPoints(0);
    reset();
    if (step == EndSequence::CLEAR_ALL) {               // after a defeat it is the same course again
        buildCourse();
        drawCourse();
    }
}

s32 SnowballSlalom::onCreate()
{
    Game::setFrameLength(1);
    GX_SetDispSelect(false);
    onLowerScreen = true;

    G2_SetBG2Control(GX_BGCNT(1, 0, 0x12, 5, 0));
    G2_BG2Mosaic(false);
    G2_SetBG2Offset(0, 0);
    G2_SetBG2Priority(2);
    G2S_SetBG2Control(GX_BGCNT(1, 0, 0x12, 5, 0));
    G2S_BG2Mosaic(false);
    G2S_SetBG2Offset(0, 0);
    G2S_SetBG2Priority(2);
    G2_SetBG3Control(GX_BGCNT(0, 0, 0x16, 5, 0));
    G2_BG3Mosaic(false);
    G2_SetBG3Offset(0, 0);
    G2_SetBG3Priority(3);
    G2S_SetBG3Control(GX_BGCNT(0, 0, 0x16, 5, 0));
    G2S_BG3Mosaic(false);
    G2S_SetBG3Offset(0, 0);
    G2S_SetBG3Priority(3);
    FS::loadFileLZ77(FILE_BG_TILES, (u8*)G2_GetBG2CharPtr() + 0x4000);
    FS::loadFileLZ77(FILE_BG_TILES, (u8*)G2S_GetBG2CharPtr() + 0x4000);
    FS::loadFileLZ77(FILE_BG3_MAP, G2_GetBG3ScrPtr());
    FS::loadFileLZ77(FILE_BG3_MAP, G2S_GetBG3ScrPtr());
    visiblePlanes |= GX_PLANE_BG2 | GX_PLANE_BG3;
    visiblePlanesSub |= GX_PLANE_BG2 | GX_PLANE_BG3;

    void* palette = FS::loadExtFile(FILE_BG_PALETTE);
    Game::flushDataCache(palette, 0x100);
    GX_LoadBGPltt(palette, 0x100, 0x100);
    GXS_LoadBGPltt(palette, 0x100, 0x100);
    FS::unloadFile(palette);
    loadGameSprites(FILE_SPRITE_TILES, FILE_SPRITE_PALETTE);

    G2_SetBG0Priority(1);
    G3X_SetFog(false, false, 2, 0x1000);
    G3X_AlphaBlend(true);
    modelData = modelFile.load();
    model.create(modelData, 0, 0);
    G2_SetBG0Priority(1);
    visiblePlanes |= GX_PLANE_BG0;

    reset();
    buildCourse();
    drawCourse();
    return 1;
}

SnowballSlalom::SnowballSlalom() : modelFile(FILE_SNOWMAN_HEAD), modelData(NULL)
{
}

Object* SnowballSlalom::create()
{
    return new SnowballSlalom;
}

static const u32 snowballSlalomArchives[] = { FS::Archive::ARCHIVE_SNOWBALL, FS::Archive::ARCHIVE_END };

GameProfile snowballSlalomProfile = {
    SnowballSlalom::create, SCENE_SNOWBALL_SLALOM, SCENE_SNOWBALL_SLALOM, 1, Sound::BGM_MINISNOW2, snowballSlalomArchives
};

}
