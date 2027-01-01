// Co-op: up to four players in one picture (decomp/include/PC/Coop.hpp). Only in the build with PC_COOP; tools/pc/build.py leaves
// this file out of the other one.
#ifdef PC_COOP
#include "PC/Coop.hpp"
#include "Actors/BossKey.hpp"
#include "Actors/Item.hpp"
#include "Entity/Actor.hpp"
#include "Entity/Process.hpp"
#include "Entity/Scene.hpp"
#include "Game/Entrance.hpp"
#include "Game/Game.hpp"
#include "Game/Stage.hpp"
#include "Game/StageCamera.hpp"
#include "Game/StageData.hpp"
#include "Game/StageHUD.hpp"
#include "Game/StageItems.hpp"
#include "Game/StageScene.hpp"
#include "Game/StageView.hpp"
#include "Game/StageZoom.hpp"
#include "Graphics/FadeMask.hpp"
#include "Graphics/Fader.hpp"
#include "Math/Math.hpp"
#include "Net/Net.hpp"
#include "PC/Achievements.hpp"
#include "PC/Link.hpp"
#include "PC/View.hpp"
#include "Physics/CollisionMgr.hpp"
#include "Player/Player.hpp"
#include "Player/PlayerAnimations.hpp"
#include "Sound/SND.hpp"
#include "Sound/SNDInternal.hpp"
#include "System/Input.hpp"
#include "System/Save.hpp"

enum { OBJECT_ITEM = 0x1F };

#define SFX_BUBBLE_IN 0x17B                 // into it: as a coin that is spat out
#define SFX_BUBBLE_OUT 0x176

#define PLAYERS_APART FX32(16)
#define EDGE FX32(10)                       // how far from the picture's sides a player stays
#define EDGE_REACH FX32(24)                 // who is further out than that isn't put back, but gets a bubble
#define EDGE_FRAMES 90                      // pushing on that long leaves behind who holds the others up
#define PULL_SPEED FX32(8)
#define FAR_FRAMES 90                       // out of the picture for so long: a bubble
#define ABOVE FX32(96)                      // out of it above isn't out of it yet
#define FOLLOW_FRAMES 36                    // from one out of a pipe to the next
#define IDLE_FRAMES 300                     // who leads and does nothing for so long gives way to one who plays

#define BUBBLE_FRAMES 60                    // at least
#define BUBBLE_REACH FX32(20)
#define BUBBLE_REACH_MOST FX32(56)          // it reaches further the longer it takes
#define BUBBLE_FAST FX32(4)
#define BUBBLE_ACCEL FX32(0.1)
#define BUBBLE_Z FX32(256)
#define BACK_FRAMES 90                      // it can't be hurt

#define ZOOM_MARGIN_X FX32(112)
#define ZOOM_MARGIN_Y FX32(112)
#define ZOOM_MOST FX32(1.5)
#define ZOOM_WIDEST FX32(496)               // so much of the terrain is loaded
#define ZOOM_OUT_STEP FX32(0.01)
#define ZOOM_IN_STEP FX32(0.004)

// Steps of Player::flagpoleTransitState().
enum { GOAL_LANDS = 8, GOAL_REMOVES_CAP = 11, GOAL_PUTS_CAP_ON = 12, GOAL_WALKS = 15, GOAL_MEGA_POSES = 18 };

extern "C" u32 PCH_event(u32 what, u32 a, u32 b, u32 c);

namespace Coop {

s32 count = 1;
bool sessionOn;

struct State {
    u8 phase;
    u8 place;                               // among those that come out one after the other, or stand side by side: from 1
    u8 step;                                // of a scene
    bool asked;                             // for the bubble
    s16 timer;
    s16 farTimer;
    s16 edgeTimer;                          // against the picture's left side less than 0
    s16 idleTimer;
    Vec2 speed;                             // of the bubble
    fx32 targetX;
};

static State states[Game::PLAYER_MAX];
static bool sceneOn;
static bool lost;                           // the course is over
static fx32 wideZoom = FX32(1);
static fx32 neededZoom = FX32(1);
static fx32 pull;                           // what pullPicture() adds

// The camera looks at the player that leads, and shift further.
static Vec2 shift;
static Vec3 ownFocus;
static Vec3 givenFocus;
static Vec3 leaderPlace;
static s32 leaderBefore;

static inline Player* get(s32 playerID) { return Game::getPlayer(playerID); }

// How far one is from the other, in an area that goes around the shorter way.
static fx32 distanceX(fx32 from, fx32 to)
{
    fx32 way = to - from;
    if (Game::wrapX != -1) {
        fx32 width = Game::wrapX + 1;
        way &= Game::wrapX;
        if (way >= width / 2)
            way -= width;
    }
    return way;
}

u8 getPhase(s32 playerID) { return states[playerID].phase; }

bool isLiving(s32 playerID)
{
    return get(playerID) != NULL && states[playerID].phase == PLAYS && !Game::getPlayerDead(playerID);
}

s32 countLiving()
{
    s32 living = 0;
    for (s32 i = 0; i < count; i++)
        living += isLiving(i);
    return living;
}

// Also those that only aren't there yet.
static bool isAlive(s32 playerID)
{
    u8 phase = states[playerID].phase;
    return isLiving(playerID) || (get(playerID) != NULL && (phase == FOLLOWS || phase == SCENE));
}

bool isLastLiving(const Player& player)
{
    for (s32 i = 0; i < count; i++) {
        if (i != player.linkedPlayerID && isAlive(i))
            return false;
    }
    return true;
}

Player* seen(s32 playerID)
{
    if (isLiving(playerID) || (playerID == (s32)Game::localPlayerID && countLiving() == 0))
        return get(playerID);
    return NULL;
}

Player* inZone(u32 zoneID)
{
    Rectangle<fx32> zone;
    if (active() && StageZone::get(zoneID, &zone) != NULL) {
        for (s32 i = 0; i < count; i++) {
            if (!isLiving(i))
                continue;
            const Vec3& place = get(i)->position;
            if (zone.x <= place.x && place.x <= zone.x + zone.width && zone.y >= place.y && place.y >= zone.y - zone.height)
                return get(i);
        }
    }
    return Game::getLocalPlayer();
}

Player* between(fx32 left, fx32 right)
{
    for (s32 i = 0; i < count; i++) {
        if (isLiving(i) && left <= get(i)->position.x && get(i)->position.x <= right)
            return get(i);
    }
    return Game::getLocalPlayer();
}

void setLeader(s32 playerID)
{
    Game::localPlayerID = playerID;
}

bool isTraveling(const Player& but)
{
    for (s32 i = 0; i < count; i++) {
        if (i != but.linkedPlayerID && isLiving(i) && get(i)->transitioningFlag)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------- from and to the program

// What a PC tells of its player, and the first one of the music, which each PC plays at a time of its own.
struct Packet {
    u16 keys;
    u8 touch;
    u8 touchX;
    u8 touchY;
    u8 music;                               // a bit for each of its events, and MUSIC_OVER
    u8 unused[56];
};
enum { MUSIC_OVER = 0x80, PAD_KEYS = 0xFFF };

static Packet given;
static Packet came[4];                      // WIFI_CONSOLE_COUNT
static u32 there;                           // a bit for each player whose PC is in this step

static void tell();

void exchange()
{
    tell();
    if (!PC_value(PC_COOP_LINKED)) {
        s32 players = PC_clamp(PC_value(PC_COOP_PLAYERS), 1, Game::PLAYER_MAX);
        there = (1 << players) - 1;
        for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
            u16 keys = PC_value(PC_COOP_KEYS_01 + i / 2) >> i % 2 * 16;
            came[i].keys = keys & PAD_KEYS;
            came[i].touch = keys >> 12 & 1;                     // (the stored item)
            came[i].touchX = 217;
            came[i].touchY = 152;
        }
        came[0].music = SND::Internal::isSeqPlaying() ? 0 : MUSIC_OVER;
        return;
    }
    TPData touch;
    Input::readTouchPad(&touch);
    given.keys = Input::readKeys();
    given.touch = touch.touch;
    given.touchX = touch.x;
    given.touchY = touch.y;
    given.music = SND::Internal::isSeqPlaying() ? 0 : MUSIC_OVER;
    for (s32 i = 0; i < 4; i++)
        given.music |= (SND::Internal::seqPlayerVariables[i] > 0) << i;
    // (without the others the game waits here, and its music and picture go on. When they are gone for good the program ends it.)
    while ((there = PCH_event(PC_EVENT_LINK, PC_LINK_STEP, (u32)&given, (u32)came)) == 0)
        Game::waitVBlankIntr();
    for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
        if (hasLeft(i))
            MI_CpuFill8(&came[i], 0, sizeof(Packet));
    }
}

bool hasLeft(s32 playerID) { return !(there & 1 << playerID); }

u16 getKeys(u32 playerID) { return came[playerID].keys; }

TPData getTouch(u32 playerID)
{
    TPData data;
    data.touch = came[playerID].touch != 0;
    data.x = came[playerID].touchX;
    data.y = came[playerID].touchY;
    data.validity = 0;
    return data;
}

void getMusicEvents(s32 events[4])
{
    if (isMusicOver())
        return;
    for (s32 i = 0; i < 4; i++)
        events[i] = came[0].music >> i & 1;
}

bool isMusicOver() { return (came[0].music & MUSIC_OVER) != 0; }

s32 touchesItem()
{
    for (s32 i = 0; i < count; i++) {
        if (Touch::isPlayerPressed(i) && isLiving(i))
            return i;
    }
    return -1;
}

// A player's sounds come from its place. (What comes from nowhere is said for the one who leads.)
void soundFrom(const Vec3* place)
{
    s32 who = Game::localPlayerID;
    for (s32 i = 0; i < count; i++) {
        if (get(i) != NULL && place == &get(i)->position)
            who = i;
    }
    PC_shared.values[PC_OUT_COOP_VOICE] = who;
}

bool isLuigiSounding() { return Game::getPlayerCharacter(PC_shared.values[PC_OUT_COOP_VOICE] & Game::PLAYER_MAX - 1) == 1; }

bool isPlayedAs(s32 characterID)
{
    for (s32 i = 0; i < count; i++) {
        if (Game::getPlayerCharacter(i) == characterID)
            return true;
    }
    return false;
}

u32 ownerOf(const Base& object)
{
    for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
        if (&object == (const Base*)Game::getPlayer(i))
            return PC_OWNER_PLAYER | i;
    }
    return object.guid;
}

// The same on all PCs if the same has happened there: where everything is, and what random numbers come next.
static u32 sumUp()
{
    u32 sum = Game::random.value * 31 + Game::randomCallCount;
    for (Base* object = ProcessManager::getNextObjectByType(OBJECT_ACTOR, NULL); object != NULL;
         object = ProcessManager::getNextObjectByType(OBJECT_ACTOR, object)) {
        const Actor& actor = *(Actor*)object;
        sum = (sum << 5 | sum >> 27) ^ (actor.guid << 16 | actor.id);
        sum = (sum << 5 | sum >> 27) ^ actor.position.x;
        sum = (sum << 5 | sum >> 27) ^ actor.position.y;
    }
    return sum;
}

static void tell()
{
    u32* values = PC_shared.values;
    values[PC_OUT_COOP_SUM] = sumUp();
    bool shown = Scene::currentSceneID == SCENE_STAGE && active() && !(Stage::busyFlags & Stage::BUSY_OPENING);
    u32 phases = 0;
    u32 lives = 0;
    for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
        lives |= PC_clamp(Game::getPlayerLives(i), 0, 255) << i * 8;
        values[PC_OUT_COOP_PLACES + i] = 0;
        if (!shown || i >= count || get(i) == NULL)
            continue;
        const Player& player = *get(i);
        phases |= states[i].phase << i * 4;
        fx32 zoom = MATH_MAX(Stage::cameraZoom[0], 1);
        fx32 x = distanceX(Stage::cameraX[0] + Stage::cameraWidth[0] / 2, player.position.x + player.centerOffset.x);
        fx32 y = -(player.position.y + player.centerOffset.y) - Stage::cameraY[0];
        s32 screenX = (FX_Div(x, zoom) + PC_playerViewWidth(0) / 2) >> 12;
        s32 screenY = FX_Div(y, zoom) >> 12;
        s32 high = FX_Div(player.centerOffset.y * 2, zoom) >> 10;
        values[PC_OUT_COOP_PLACES + i] = PC_clamp(high, 1, 255) << 24 | (PC_clamp(screenX, -2048, 2047) & 0xFFF) << 12 | PC_clamp(screenY, -2048, 2047) & 0xFFF;
    }
    if (shown)
        phases |= Game::localPlayerID << 16 | 1 << 24;
    values[PC_OUT_COOP_PHASES] = phases;
    values[PC_OUT_COOP_LIVES] = lives;
}

// ---------------------------------------------------------------- the course

void beginLevel()
{
    s32 players = PC_clamp(PC_value(PC_COOP_PLAYERS), 1, Game::PLAYER_MAX);
    if (Game::isVS())
        players = 1;
    sessionOn = players > 1;
    bool alone = Game::mapFlags & Game::MAP_TOAD_HOUSE || Game::currentWorldNode == StageHUD::NODE_WARP_CANNON;
    count = alone ? 1 : players;
    sceneOn = false;
    lost = false;
    u32 characters = PC_value(PC_COOP_CHARACTERS);
    for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
        MI_CpuFill8(&states[i], 0, sizeof(State));
        if (i == 0 || !sessionOn)
            continue;
        Game::setPlayerCharacter(i, characters >> i * 8 & 1);
        Input::setPlayerMapping(characters >> (i * 8 + 1) & 1, i);
        if (Game::getPlayerPowerup(i) == POWERUP_MEGA)
            Game::setPlayerPowerup(i, POWERUP_SUPER);
    }
    if (sessionOn) {
        for (s32 i = 0; i < players; i++) {
            if (Game::getPlayerLives(i) <= 0)
                Game::setPlayerLives(i, LIVES);
            if (i > 0 && hasLeft(i))
                states[i].phase = OUT;
        }
    }
    Game::setPlayerSpawnMask((1 << count) - 1);
}

void beginArea()
{
    if (!active())
        return;
    sceneOn = false;
    shift.x = 0;
    shift.y = 0;
    wideZoom = FX32(1);
    neededZoom = FX32(1);
    pull = 0;
    for (s32 i = 0; i < count; i++) {
        State& state = states[i];
        if (state.phase != OUT)
            state.phase = PLAYS;
        state.timer = 0;
        state.farTimer = 0;
        state.edgeTimer = 0;
        state.asked = false;
    }
    if (states[Game::localPlayerID].phase == OUT) {
        for (s32 i = 0; i < count; i++) {
            if (states[i].phase != OUT) {
                setLeader(i);
                break;
            }
        }
    }
    leaderBefore = Game::localPlayerID;
}

static bool canStandAt(fx32 x, fx32 y)
{
    if (x < Stage::viewSides[0].left + FX32(8) || x > Stage::viewSides[0].right - FX32(8))
        return false;
    return !CollisionMgr::scanSolidTile(x, y + FX32(8)) && !CollisionMgr::scanSolidTile(x, y + FX32(24))
        && CollisionMgr::scanSolidTile(x, y - FX32(4));
}

static inline bool comesOutAlone(u8 spawnType)
{
    switch (spawnType) {
    case SPAWN_NORMAL:
    case SPAWN_FALLING:
    case SPAWN_GROUND_POUNDING:
    case SPAWN_SLIDING:
    case SPAWN_SWIMMING:
    case SPAWN_TRANSIT_NORMAL:
        return false;
    }
    return true;
}

void placePlayers(u8 spawnType)
{
    static const s8 sides[] = { -1, 1, -2, 2, -3, 3, -4, 4 };
    if (!active())
        return;
    // Who leads comes in at the entrance; the others where there is room beside it.
    Vec3 place = Stage::spawnPositions[0];
    u32 side = 0;
    u8 waiting = 0;
    for (s32 i = 0; i < count; i++) {
        Stage::spawnPositions[i] = place;
        if (i == (s32)Game::localPlayerID || states[i].phase == OUT)
            continue;
        bool found = false;
        if (!comesOutAlone(spawnType)) {
            for (; side < sizeof(sides) && !found; side++) {
                fx32 x = place.x + sides[side] * PLAYERS_APART;
                if (spawnType == SPAWN_SWIMMING || spawnType == SPAWN_FALLING ? !CollisionMgr::scanSolidTile(x, place.y + FX32(8))
                                                                              : canStandAt(x, place.y)) {
                    Stage::spawnPositions[i].x = x;
                    found = true;
                }
            }
        }
        if (!found) {
            states[i].phase = FOLLOWS;
            states[i].place = ++waiting;
            states[i].timer = waiting * FOLLOW_FRAMES;
        }
    }
}

bool followsOut(Player& player, u8 spawnType)
{
    u8 phase = states[player.linkedPlayerID].phase;
    if (phase != FOLLOWS && phase != OUT)
        return false;
    player.subActionFlag |= PlayerBase::SUB_ACTION_INVISIBLE;
    player.switchTransitionState(&Player::coopTransitState, NULL);
    return true;
}

// ---------------------------------------------------------------- the picture

static inline fx32 pictureLeft() { return Stage::cameraX[0]; }
static inline fx32 pictureRight() { return Stage::cameraX[0] + Stage::cameraWidth[0]; }
static inline fx32 pictureTop() { return -Stage::cameraY[0]; }
static inline fx32 pictureBottom() { return -(Stage::cameraY[0] + Stage::cameraHeight[0]); }

// Not yet while a beaten boss's key lies there: somebody has to get to it.
static bool isOver()
{
    return Stage::endFlags & Stage::END_ANY_PLAYER
        && (sceneOn || ProcessManager::getNextObjectByObjectID(BossKey::BOSS_KEY_ID, NULL) == NULL);
}

static inline bool goesAround() { return Stage::hasSetting(STAGE_WRAP_AROUND); }

static fx32 widestZoom()
{
    fx32 width = PC_playerViewWidth(0);
    fx32 most = MATH_MIN(ZOOM_MOST, FX_Div(ZOOM_WIDEST, width));
    u8 viewID = Game::getLocalPlayer()->viewID;
    most = MATH_MIN(most, FX_Div(FX32(StageView::getWidth(viewID)), width));
    most = MATH_MIN(most, FX_Div(FX32(StageView::getHeight(viewID)), FX32(192)));
    return most;
}

static inline bool canZoom()
{
    return active() && !goesAround() && !sceneOn && !isOver()
        && Stage::stageLayout->autoScrollNodes[0] == StageLayout::AUTO_SCROLL_OFF
        && Stage::zoomCenter == Stage::ZOOM_AROUND_FOCUS && !(Stage::busyFlags & Stage::BUSY_OPENING);
}

fx32 getZoom(fx32 zoom)
{
    if (!active())
        return zoom;
    fx32 target = canZoom() ? neededZoom : FX32(1);
    if (wideZoom < target)
        wideZoom = MATH_MIN(wideZoom + ZOOM_OUT_STEP, target);
    else if (wideZoom > target)
        wideZoom = MATH_MAX(wideZoom - ZOOM_IN_STEP, target);
    return wideZoom > FX32(1) ? MATH_MAX(zoom, wideZoom) : zoom;        // (a scene may want a close-up)
}

void updateCamera()
{
    Player& leader = *Game::getLocalPlayer();
    // What else moves the camera (a boss's scene, a way through a pipe) has given it another focus since.
    const Vec3& focus = Stage::cameraFocus[0];
    if (focus.x != givenFocus.x || focus.y != givenFocus.y) {
        ownFocus = focus;
        shift.x = 0;
        shift.y = 0;
    } else if (leaderBefore != (s32)Game::localPlayerID) {
        shift.x += distanceX(leader.position.x, ownFocus.x);
        shift.y += ownFocus.y - leader.position.y;
        ownFocus = leader.position;
        leader.cameraMode = PlayerBase::CAMERA_FOLLOWS;
    }
    leaderBefore = Game::localPlayerID;

    Stage::cameraFocus[0] = ownFocus;
    leader.followCamera(0);
    ownFocus = Stage::cameraFocus[0];

    Vec2 target(0, 0);
    neededZoom = FX32(1);
    bool group = !sceneOn && !leader.transitioningFlag && !isOver() && countLiving() > 1;
    if (group) {
        fx32 left = 0, right = 0, bottom = 0, top = 0;
        for (s32 i = 0; i < count; i++) {
            if (!isLiving(i))
                continue;
            fx32 x = distanceX(ownFocus.x, get(i)->position.x);
            fx32 y = get(i)->position.y - ownFocus.y;
            left = MATH_MIN(left, x);
            right = MATH_MAX(right, x);
            bottom = MATH_MIN(bottom, y);
            top = MATH_MAX(top, y);
        }
        fx32 most = canZoom() ? widestZoom() : FX32(1);
        fx32 width = PC_playerViewWidth(0);
        if (right - left <= FX_Mul(width, most) + EDGE_REACH) {
            target.x = (left + right) / 2;
            neededZoom = FX_Div(right - left + ZOOM_MARGIN_X, width);
        }
        if (top - bottom <= FX_Mul(FX32(192), most) - FX32(48)) {
            target.y = (bottom + top) / 2;
            neededZoom = MATH_MAX(neededZoom, FX_Div(top - bottom + ZOOM_MARGIN_Y, FX32(192)));
        }
        neededZoom = MATH_MAX(MATH_MIN(neededZoom, most), FX32(1));
    }
    Math::lerpFx32(shift.x, target.x, FX32(0.125), FX32(6), FX32(0.25));
    Math::lerpFx32(shift.y, target.y, FX32(0.125), FX32(5), FX32(0.25));
    leaderPlace = leader.position;
    givenFocus = ownFocus;
    givenFocus.x += shift.x;
    givenFocus.y += shift.y;
    Stage::cameraFocus[0] = givenFocus;
}

// The camera looks ahead of whom it follows and comes after the middle with some delay. Without this it would take along
// who is behind, before the one in front is at the other side.
fx32 pullPicture(fx32 left)
{
    if (!active())
        return 0;
    fx32 needed = 0;
    if (!goesAround() && !sceneOn && !isOver() && countLiving() > 1 && !Game::getLocalPlayer()->transitioningFlag) {
        fx32 first = 0, last = 0;
        bool any = false;
        for (s32 i = 0; i < count; i++) {
            if (!isLiving(i) || get(i)->transitioningFlag)
                continue;
            fx32 x = get(i)->position.x;
            first = any ? MATH_MIN(first, x) : x;
            last = any ? MATH_MAX(last, x) : x;
            any = true;
        }
        fx32 width = Stage::cameraWidth[0];
        fx32 most = first - EDGE - FX32(2);                 // where the picture may begin
        fx32 least = last + EDGE + FX32(2) - width;
        if (any && last - first <= width + EDGE_REACH)
            needed = (least > most ? (least + most) / 2 : PC_clamp(left, least, most)) - left;
    }
    Math::stepFx(pull, needed, PULL_SPEED);
    return pull;
}

bool keepInPicture(Player& player)
{
    if (!active() || goesAround() || sceneOn || countLiving() < 2 || player.transitioningFlag)
        return false;
    State& state = states[player.linkedPlayerID];
    fx32 left = pictureLeft() + EDGE;
    fx32 right = pictureRight() - EDGE;
    fx32& x = player.position.x;
    if (x < left && x > left - EDGE_REACH) {
        x = left;
        player.environmentFlag |= PlayerBase::ENVIRONMENT_LEFT_END;
        if (player.velH < 0) {
            state.edgeTimer = MATH_MIN(state.edgeTimer, 0) - 1;
            player.velH = player.direction == StageActor::LEFT ? -1 : 0;
            return true;
        }
    } else if (x > right && x < right + EDGE_REACH) {
        x = right;
        player.environmentFlag |= PlayerBase::ENVIRONMENT_RIGHT_END;
        if (player.velH > 0) {
            state.edgeTimer = MATH_MAX(state.edgeTimer, 0) + 1;
            player.velH = player.direction == StageActor::RIGHT ? 1 : 0;
            return true;
        }
    } else {
        state.edgeTimer = 0;
    }
    return false;
}

bool fallsOut(const Player& player)
{
    if (!active() || isLastLiving(player))
        return true;
    fx32 bottom = Stage::lockedBottom[0] != 0 ? Stage::lockedBottom[0] : Stage::stageLayout->scrollLimitBottom[0];
    return -player.position.y - FX32(24) > bottom;
}

static bool isOutOfPicture(const Player& player)
{
    const Vec3& place = player.position;
    fx32 x = pictureLeft() + distanceX(pictureLeft() + Stage::cameraWidth[0] / 2, place.x) + Stage::cameraWidth[0] / 2;
    return x < pictureLeft() - FX32(8) || x > pictureRight() + FX32(8) || place.y > pictureTop() + ABOVE
        || place.y + FX32(24) < pictureBottom();
}

// ---------------------------------------------------------------- bubbles

void enterBubble(Player& player, bool fromAbove)
{
    State& state = states[player.linkedPlayerID];
    player.coopReset();
    state.phase = BUBBLE;
    state.timer = 0;
    state.asked = false;
    state.speed.x = 0;
    state.speed.y = 0;
    fx32 left = pictureLeft() + FX32(16);
    fx32 right = pictureRight() - FX32(16);
    Vec3& place = player.position;
    if (fromAbove) {
        s32 across = player.linkedPlayerID * 2 + 1;
        place.x = left + (right - left) / (Game::PLAYER_MAX * 2) * across;
        place.y = pictureTop() + FX32(24);
    } else {
        place.x = PC_clamp(place.x, left, right);
        place.y = PC_clamp(place.y, pictureBottom() + FX32(16), pictureTop() - FX32(24));
    }
    place.z = BUBBLE_Z;
    player.visibleFlag = true;
    player.subActionFlag &= ~PlayerBase::SUB_ACTION_INVISIBLE;
    player.switchTransitionState(&Player::coopTransitState, NULL);
    player.setAnimation(ANIM_SWIM_WAIT, false, Player::FRAME_RESTART, FX32(1), 0);
    SND::playSFX(SFX_BUBBLE_IN, &place);
}

static Player* findNearest(const Player& player)
{
    Player* nearest = NULL;
    fx32 least = 0;
    for (s32 i = 0; i < count; i++) {
        if (i == player.linkedPlayerID || !isLiving(i))
            continue;
        const Vec3& place = get(i)->position;
        fx32 distance = MATH_ABS(distanceX(player.position.x, place.x)) + MATH_ABS(place.y - player.position.y);
        if (nearest == NULL || distance < least) {
            nearest = get(i);
            least = distance;
        }
    }
    return nearest;
}

static inline bool canComeBackAt(const Player& there)
{
    if (there.transitioningFlag || there.constrainedMovement != PlayerBase::CONSTRAINED_NONE || there.powerupSwitchStep != 0)
        return false;
    // A mini player may be where there is no room for another.
    return !there.isMini() || !CollisionMgr::scanSolidTile(there.position.x, there.position.y + FX32(14));
}

static void comeBack(Player& player, const Player& there)
{
    player.viewID = there.viewID;
    player.position = there.position;
    u16 keys = Input::playerKeysHeld[player.linkedPlayerID] & (PAD_KEY_LEFT | PAD_KEY_RIGHT);
    player.direction = keys == PAD_KEY_LEFT ? StageActor::LEFT : keys == PAD_KEY_RIGHT ? StageActor::RIGHT : there.direction;
    player.reset();
    player.coopStand();
    player.collisionMgr.forgetLastPosition();
    states[player.linkedPlayerID].phase = PLAYS;
    states[player.linkedPlayerID].farTimer = 0;
    states[player.linkedPlayerID].edgeTimer = 0;
    player.switchTransitionState(&Player::defaultTransitState, NULL);
    player.updateFirstLiquidCollision();
    player.damageCooldown = BACK_FRAMES;
    player.physicsFlag |= PlayerBase::PHYSICS_ENTRANCE_OUT;
}

static void updateBubble(Player& player)
{
    State& state = states[player.linkedPlayerID];
    if (state.timer < 0x7000)
        state.timer++;
    Player* target = findNearest(player);
    Vec3& place = player.position;
    if (target != NULL) {
        fx32 x = distanceX(place.x, target->position.x);
        fx32 y = target->position.y + FX32(4) - place.y;
        fx32 distance = MATH_MAX(MATH_ABS(x), MATH_ABS(y));
        bool held = state.asked && Input::playerKeysHeld[player.linkedPlayerID] & KEY_BUBBLE;
        fx32 late = MATH_MAX(state.timer - BUBBLE_FRAMES, 0) * FX32(0.25);
        if (state.timer >= BUBBLE_FRAMES && distance < MATH_MIN(BUBBLE_REACH + late, BUBBLE_REACH_MOST) && !held
            && canComeBackAt(*target)) {
            SND::playSFX(SFX_BUBBLE_OUT, &place);
            comeBack(player, *target);
            return;
        }
        // The further it is away, the faster it gets there.
        fx32 fastest = PC_clamp(distance / 32, FX32(0.75), BUBBLE_FAST);
        if (held)
            fastest = FX32(1);
        Vec2 speed(PC_clamp(x / 16, -fastest, fastest), PC_clamp(y / 16, -fastest, fastest));
        if (!held)
            speed.x += PC_clamp(target->lastStep.x, -BUBBLE_FAST, BUBBLE_FAST);     // (else it stays behind one that runs)
        Math::stepFx(state.speed.x, speed.x, BUBBLE_ACCEL);
        Math::stepFx(state.speed.y, speed.y, BUBBLE_ACCEL);
        player.viewID = target->viewID;
        u16 keys = Input::playerKeysHeld[player.linkedPlayerID] & (PAD_KEY_LEFT | PAD_KEY_RIGHT);
        if (keys == PAD_KEY_LEFT || keys == PAD_KEY_RIGHT)
            player.direction = keys == PAD_KEY_LEFT ? StageActor::LEFT : StageActor::RIGHT;
    } else {
        Math::stepFx(state.speed.x, (fx32)0, BUBBLE_ACCEL);
        Math::stepFx(state.speed.y, (fx32)0, BUBBLE_ACCEL);
    }
    place.x += state.speed.x;
    place.y += state.speed.y + FX_Sin((s16)(state.timer * 0x300)) / 4;
    player.turnToDirection(false);
}

// ---------------------------------------------------------------- items

void spawnForOthers(u32 itemSettings, const Vec3& place)
{
    if (!active())
        return;
    u32 item = itemSettings & Item::SETTING_ITEM;
    if (item != ITEM_MUSHROOM_FLOWER && item != ITEM_FLOWER && item != ITEM_BLUE_SHELL && item != ITEM_MINI_MUSHROOM)
        return;
    // One comes out as always, and the others fly out to the sides.
    s32 hitterID = itemSettings >> ITEM_PLAYER_SHIFT & 3;
    u32 direction = itemSettings >> ITEM_DIRECTION_SHIFT & 1;
    for (s32 i = 0; i < count; i++) {
        if (i == hitterID || states[i].phase == OUT || get(i) == NULL)
            continue;
        direction ^= 1;
        u32 bits = item | i << ITEM_PLAYER_SHIFT | direction << ITEM_DIRECTION_SHIFT
            | Item::SPAWN_THROWN << Item::SETTING_BEHAVIOR_SHIFT | ITEM_IN_FRONT;
        Actor::spawnActor(OBJECT_ITEM, bits, &place, NULL, NULL, NULL);
    }
}

// ---------------------------------------------------------------- dying

void onDeathBegins(Player& player)
{
    states[player.linkedPlayerID].phase = DYING;
}

static void loseCourse()
{
    if (lost)
        return;
    lost = true;
    Game::fader.fadeMaskShape[0] = FadeMask::BOWSER;
    bool someLeft = false;
    for (s32 i = 0; i < count; i++)
        someLeft |= Game::getPlayerLives(i) > 0;
    if (someLeft) {
        Stage::exitLevel(Stage::EXIT_NONE);
        return;
    }
    Save::onGameOver(Save::optionSave.activeSlot, &Save::mainSave);
    Stage::switchScene(SCENE_GAME_OVER, 0);
}

static void hide(Player& player, u8 phase)
{
    states[player.linkedPlayerID].phase = phase;
    player.subActionFlag |= PlayerBase::SUB_ACTION_INVISIBLE;
    player.switchTransitionState(&Player::coopTransitState, NULL);
    player.subActionFlag |= PlayerBase::SUB_ACTION_INVISIBLE;
}

static s32 loseLife(Player& player)
{
    s32 lives = Game::losePlayerLife(player.linkedPlayerID);
    Game::addPlayerDeath(player.linkedPlayerID);
    player.defeatedFlag = true;
    return lives;
}

void onDeathOver(Player& player)
{
    s32 playerID = player.linkedPlayerID;
    if (player.defeatedFlag || states[playerID].phase != DYING)
        return;
    s32 lives = loseLife(player);
    bool someAlive = false;
    bool someFalling = false;
    for (s32 i = 0; i < count; i++) {
        if (i != playerID) {
            someAlive |= isAlive(i);
            someFalling |= states[i].phase == DYING;
        }
    }
    if (someAlive && Stage::getSecondsLeft() != 0) {
        player.coopReset();
        if (lives > 0) {
            player.applyNewPowerup(POWERUP_SMALL);
            enterBubble(player, true);
        } else {
            hide(player, OUT);
        }
        return;
    }
    states[playerID].phase = WAITS;
    if (!someAlive && !someFalling)
        loseCourse();
}

// ---------------------------------------------------------------- pipes and doors

void onTravelBegins(Player& player)
{
    if (!active())
        return;
    setLeader(player.linkedPlayerID);
    player.signalLocked();
}

void onTravelMoves(Player& player)
{
    if (!active())
        return;
    u8 waiting = 0;
    for (s32 i = 0; i < count; i++) {
        Player* other = get(i);
        State& state = states[i];
        if (i == player.linkedPlayerID || other == NULL || state.phase == OUT)
            continue;
        other->updateLocked = false;
        if (state.phase == DYING || state.phase == WAITS) {
            if ((state.phase == DYING ? loseLife(*other) : Game::getPlayerLives(i)) <= 0) {
                hide(*other, OUT);
                continue;
            }
            other->applyNewPowerup(POWERUP_SMALL);
        }
        other->coopReset();
        other->position = player.position;
        other->viewID = player.viewID;
        other->direction = player.direction;
        state.place = ++waiting;
        state.timer = waiting * FOLLOW_FRAMES;
        hide(*other, FOLLOWS);
    }
    shift.x = 0;
    shift.y = 0;
    givenFocus = player.position;
    ownFocus = player.position;
}

static void updateFollowing(Player& player)
{
    State& state = states[player.linkedPlayerID];
    const Player& leader = *Game::getLocalPlayer();
    if (leader.transitionState == &Player::viewTransitState || !Game::fader.fadedIn())
        return;
    if (--state.timer > 0)
        return;
    const Vec3 place = Entrance::accessEntrance(Entrance::spawnEntranceID[0], 0);
    player.position.x = place.x;
    player.position.y = place.y;
    player.reset();
    player.coopStand();
    state.phase = PLAYS;
    state.farTimer = 0;
    player.subActionFlag &= ~PlayerBase::SUB_ACTION_INVISIBLE;
    player.visibleFlag = true;
    EntranceType type = (EntranceType)Entrance::spawnEntrance[0]->type;
    player.beginEntrancePose(type);
    player.beginEntranceTransition(type);
    player.transitEntranceSpawn(type);
    if (player.transitionState == &Player::coopTransitState)
        player.switchTransitionState(&Player::defaultTransitState, NULL);
    player.damageCooldown = MATH_MAX(player.damageCooldown, FOLLOW_FRAMES);
    player.physicsFlag |= PlayerBase::PHYSICS_ENTRANCE_OUT;
}

// ---------------------------------------------------------------- the end of a course, and other scenes

static bool isSceneState(const Player& player)
{
    return player.transitionState == &Player::flagpoleTransitState || player.transitionState == &Player::bossVictoryTransitState
        || player.transitionState == &Player::bossDefeatTransitState || player.transitionState == &Player::bossCutsceneTransitState
        || player.transitionState == &Player::cutsceneTransitState
        || player.transitionState == &Player::bowserJrVictoryTransitState;
}

void onSceneBegins(Player& player)
{
    if (!active() || sceneOn)
        return;
    sceneOn = true;
    setLeader(player.linkedPlayerID);
    u8 place = 0;
    for (s32 i = 0; i < count; i++) {
        Player* other = get(i);
        State& state = states[i];
        if (i == player.linkedPlayerID || other == NULL || !isLiving(i))
            continue;
        fx32 fall = MATH_MIN(other->velocity.y, 0);
        other->coopReset();
        other->velocity.y = fall;
        state.phase = SCENE;
        state.step = 0;
        state.timer = 0;
        state.place = ++place;
        other->switchTransitionState(&Player::coopTransitState, NULL);
    }
}

void onSceneEnds()
{
    sceneOn = false;
    for (s32 i = 0; i < count; i++) {
        if (states[i].phase != SCENE)
            continue;
        states[i].phase = PLAYS;
        states[i].farTimer = 0;
        get(i)->endCutscene();
    }
}

void onGoal(Player& winner)
{
    onSceneBegins(winner);
}

enum { SCENE_WALKS = 2 };

static void walkOn(Player& player, State& state)
{
    player.cutsceneBeginWalk(false);
    player.velH = PC_clamp((state.targetX - player.position.x) / 48, FX32(1.5), FX32(3));
    player.targetVelH = player.velH;
    state.step = SCENE_WALKS;
}

static void updateScene(Player& player)
{
    enum { FALLS, WAITS_FOR_POLE, WALKS_UP, HOPS, STANDS, GREETS, WAITS_TO_GO, GOES, IS_THERE };

    State& state = states[player.linkedPlayerID];
    const Player& leader = *Game::getLocalPlayer();
    bool goal = leader.transitionState == &Player::flagpoleTransitState;
    s32 leaderStep = leader.transitionStateStep;
    bool leaves = goal && leaderStep >= GOAL_WALKS && leaderStep < GOAL_MEGA_POSES;
    switch (state.step) {
    case FALLS:
        player.velH = 0;
        player.targetVelH = 0;
        player.accelV = FX32(-0.34375);
        player.targetVelV = FX32(-4);
        if (player.cutsceneUpdateJump()) {
            player.setAnimation(player.isMega() ? ANIM_MEGA_WAIT : ANIM_WAIT, true, Player::FRAME_RESTART, FX32(1), 0);
            state.step = WAITS_FOR_POLE;
        } else if (player.position.y + FX32(32) < pictureBottom()) {
            state.step = IS_THERE;                      // it was over a pit
            player.subActionFlag |= PlayerBase::SUB_ACTION_INVISIBLE;
        } else if (player.animID != ANIM_JUMP_2) {
            player.setAnimation(ANIM_JUMP_2, true, Player::FRAME_RESTART, FX32(1), 0);
        }
        break;

    case WAITS_FOR_POLE:
        if (goal) {
            // Beside where the winner comes to stand.
            static const s8 besides[] = { 0, 24, -20, 44 };
            state.targetX = leader.entrancePosition.x + FX32(48) + besides[state.place & 3] * FX32(1);
            if (leaderStep >= GOAL_LANDS - 2) {
                state.step = STANDS;
                if (player.position.x < state.targetX)
                    walkOn(player, state);
            }
        } else {
            player.direction = leader.position.x < player.position.x ? StageActor::LEFT : StageActor::RIGHT;
            player.turnToDirection(false);
            if (!player.cutsceneUpdateJump())
                state.step = FALLS;                     // what it stood on is gone
        }
        break;

    case WALKS_UP:
        if (player.cutsceneUpdateWalk(false) && player.position.x < state.targetX) {
            // The pole's foot is in the way.
            player.velocity.y = FX32(4.5);
            player.velH = FX32(1.5);
            player.targetVelH = FX32(1.5);
            player.setAnimation(ANIM_JUMP, true, Player::FRAME_RESTART, FX32(1), 0);
            state.step = HOPS;
        } else if (player.position.x >= state.targetX) {
            player.velH = 0;
            player.targetVelH = 0;
            player.cutsceneBeginIdlePose();
            state.step = STANDS;
        }
        if (leaves)
            state.step = WAITS_TO_GO;
        break;

    case HOPS:
        player.velH = FX32(1.5);
        if (player.cutsceneUpdateJump())
            walkOn(player, state);
        break;

    case STANDS:
        player.goalFaceCamera();
        if (leaderStep >= GOAL_REMOVES_CAP) {
            player.goalBeginRemoveCap();
            state.step = GREETS;
        }
        break;

    case GREETS:
        player.goalFaceCamera();
        if (state.timer == 0) {
            if (player.goalUpdateRemoveCap())
                state.timer = 1;
        } else if (leaderStep != GOAL_REMOVES_CAP) {
            if (state.timer == 1) {
                state.timer = 2;
                player.setBodyAnimationSpeed(FX32(1));
            }
            if (player.goalUpdatePutCap())
                state.step = WAITS_TO_GO;
        }
        break;

    case WAITS_TO_GO:
        if (leaves) {
            player.model.flags &= ~PlayerModel::RENDER_SEPARATE_CAP;
            player.cutsceneBeginWalk(false);
            player.velH = FX32(1.5);
            player.targetVelH = FX32(1.5);
            player.position.z = FX32(-128) - state.place * FX32(8);
            state.step = GOES;
        }
        break;

    case GOES:
        if (player.cutsceneUpdateWalk(false)) {
            state.step = IS_THERE;
            player.subActionFlag |= PlayerBase::SUB_ACTION_INVISIBLE;
        }
        break;
    }
}

// ---------------------------------------------------------------- each frame

bool updateTransition(Player& player)
{
    switch (player.transitionStateStep) {
    case Player::STEP_BEGIN:
        player.transitionStateStep++;
        // Nothing else has to wait for this one.
        player.endTransition();
        player.transitioningFlag = true;
        player.activeCollider.collisionState |= ActiveCollider::DISABLED;
        return true;
    case Player::STEP_END:
        player.model.flags &= ~PlayerModel::RENDER_SEPARATE_CAP;
        return true;
    }
    switch (states[player.linkedPlayerID].phase) {
    case BUBBLE:
        updateBubble(player);
        break;
    case FOLLOWS:
        updateFollowing(player);
        return true;
    case SCENE:
        updateScene(player);
        break;
    default:
        return true;
    }
    if (player.transitionState == &Player::coopTransitState)
        player.updateAnimation();
    return true;
}

static void chooseLeader()
{
    s32 leaderID = Game::localPlayerID;
    s32 best = -1;
    for (s32 i = 0; i < count; i++) {
        if (isLiving(i) && (best < 0 || states[i].idleTimer < states[best].idleTimer))
            best = i;
    }
    if (best < 0)
        return;
    if (!isLiving(leaderID) || (states[leaderID].idleTimer > IDLE_FRAMES && states[best].idleTimer < IDLE_FRAMES / 10
                                && !get(leaderID)->transitioningFlag))
        setLeader(best);
}

// Whose PC is gone is taken out, as soon as somebody else is there to go on.
static void letGo()
{
    for (s32 i = 0; i < count; i++) {
        u8 phase = states[i].phase;
        if (!hasLeft(i) || get(i) == NULL || !(phase == BUBBLE || (phase == PLAYS && countLiving() > 1)) || get(i)->transitioningFlag)
            continue;
        get(i)->coopReset();
        hide(*get(i), OUT);
    }
}

void update()
{
    if (!active())
        return;
    if (!sceneOn && !isOver())
        letGo();
    Player* leader = Game::getLocalPlayer();
    if (sceneOn && !isSceneState(*leader) && !(Stage::endFlags & Stage::END_ANY_PLAYER))
        onSceneEnds();
    for (s32 i = 0; i < count; i++) {
        State& state = states[i];
        if (Input::playerKeysHeld[i] != 0)
            state.idleTimer = 0;
        else if (state.idleTimer < 0x7000)
            state.idleTimer++;
    }
    if (!sceneOn)
        chooseLeader();
    if (sceneOn || isOver() || !Game::fader.fadedIn())
        return;

    s32 leaderID = Game::localPlayerID;
    s32 pushedOut = 0;
    bool pushesLeft = false, pushesRight = false;
    for (s32 i = 0; i < count; i++) {
        State& state = states[i];
        if (!isLiving(i) || countLiving() < 2)
            continue;
        Player& player = *get(i);
        if (player.transitioningFlag || player.constrainedMovement == PlayerBase::CONSTRAINED_CANNON
            || player.constrainedMovement == PlayerBase::CONSTRAINED_DAMAGED) {
            state.farTimer = 0;
            continue;
        }
        if (Input::playerKeysPressed[i] & KEY_BUBBLE) {
            enterBubble(player, false);
            state.asked = true;
            continue;
        }
        if (i != leaderID && isOutOfPicture(player)) {
            if (++state.farTimer >= FAR_FRAMES)
                enterBubble(player, false);
            continue;
        }
        state.farTimer = 0;
        pushesLeft |= state.edgeTimer < 0;
        pushesRight |= state.edgeTimer > 0;
        if (MATH_ABS(state.edgeTimer) >= EDGE_FRAMES)
            pushedOut = state.edgeTimer < 0 ? -1 : 1;
    }
    if (pushedOut == 0 || (pushesLeft && pushesRight))      // (who want to go apart hold each other up)
        return;
    // Who is at the other side holds them up.
    for (s32 i = 0; i < count; i++) {
        states[i].edgeTimer = 0;
        if (!isLiving(i) || countLiving() < 2 || get(i)->transitioningFlag)
            continue;
        fx32 x = get(i)->position.x;
        if (pushedOut < 0 ? x > pictureRight() - EDGE - FX32(24) : x < pictureLeft() + EDGE + FX32(24))
            enterBubble(*get(i), false);
    }
}

}

// ---------------------------------------------------------------- the player's part

bool Player::coopTransitState(void* arg)
{
    return Coop::updateTransition(*this);
}

void Player::applyNewPowerup(PowerupState powerup)
{
    currentPowerup = powerup;
    previousPowerup = powerup;
    runtimePowerup = powerup;
}

// Out of whatever it was doing.
void Player::coopReset()
{
    tryReleaseHeldActor();
    if (linkedActor != NULL)
        setLinkedActor(NULL);
    if (runtimePowerup == POWERUP_MEGA || currentPowerup == POWERUP_MEGA)
        applyNewPowerup(POWERUP_SUPER);
    else
        applyNewPowerup((PowerupState)runtimePowerup);
    Game::setMegaTimer(linkedPlayerID, 0);
    Game::setMiniShockedTimer(linkedPlayerID, 0);
    Game::setStarmanTimer(linkedPlayerID, 0);
    disableStarmanState();
    disableInvincibility();
    restoreTextures();
    emptyTransitFunc();
    defeatedFlag = false;
    hitsTiles = true;
    actionFlag = 0;
    subActionFlag = 0;
    physicsFlag = 0;
    constrainedMovement = CONSTRAINED_NONE;
    powerupSwitchStep = 0;
    powerupScaleOffset = 0;
    velH = 0;
    targetVelH = 0;
    velocity = Vec3(0, 0, 0);
    externalForce = Vec3(0, 0, 0);
    rotation.x = 0;
    rotation.z = 0;
    model.flags &= ~(PlayerModel::RENDER_DEAD_HEAD | PlayerModel::RENDER_SEPARATE_CAP);
    u32 blend = 0;
    switchMainState(&Player::idleState, &blend);
    model.switchBodyAnimations(modelID, powerupParams[runtimePowerup].modelID);
    setHeadAnimation(0);
    reset();
    cameraMode = CAMERA_FOLLOWS;
}

// reset() takes away what makes it walk: until the next state it could only turn around or jump. So it begins to stand anew.
void Player::coopStand()
{
    u32 blend = 0;
    mainState = NULL;
    switchMainState(&Player::idleState, &blend);
}
#endif
