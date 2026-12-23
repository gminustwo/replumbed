// ov000
#include "Game/StageObjects.hpp"
#include "Game/Game.hpp"
#include "Graphics/Fader.hpp"
#include "Math/Math.hpp"
#include "Net/Net.hpp"
#include "Player/Player.hpp"

const u16 Stage::startObjects[] = {
    100, 98, 198, 199, 195, 196, 218, 276, 280, 293, 294, 305, 306, 0xFFFF
};

s32 Stage::lastSpawnEdgeY[2];
s32 Stage::lastSpawnY[2];
s32 Stage::lastSpawnX[2];
s32 Stage::lastSpawnEdgeX[2];
u8* Stage::spawningFlags;
EventMask Stage::spawningEvents;

// How far around the screen objects are made, in pixels.
enum {
    MARGIN_LEFT = 32,
    MARGIN_RIGHT = 48,
    MARGIN_TOP = 16,
    MARGIN_BOTTOM = 32
};

// A box by its middle, in pixels, y downward.
struct SpawnArea {
    s32 x;
    s32 y;
    s32 halfWidth;
    s32 halfHeight;

    void setAroundCamera(u8 playerID)
    {
        s32 left = (Stage::cameraX[playerID] >> 12) - MARGIN_LEFT;
        s32 top = (Stage::cameraY[playerID] >> 12) - MARGIN_TOP;
        s32 right = (Stage::cameraX[playerID] >> 12) + (Stage::cameraWidth[playerID] >> 12) + MARGIN_RIGHT;
        s32 bottom = (Stage::cameraY[playerID] >> 12) + (Stage::cameraHeight[playerID] >> 12) + MARGIN_BOTTOM;
        halfWidth = (right - left) >> 1;
        halfHeight = (bottom - top) >> 1;
        x = left + halfWidth;
        y = top + halfHeight;
    }

    void setToObject(const StageObject& object, const ObjectInfo& info)
    {
        halfWidth = info.width * 16 >> 1;
        halfHeight = info.height * 16 >> 1;
        x = (object.x + info.boxX) * 16 + halfWidth;
        y = (object.y + info.boxY) * 16 + halfHeight;
    }

    // In a stage that goes around: moves it one round when it is nearer that way.
    void wrapTowards(s32 otherX)
    {
        s32 round = (Game::wrapX + 1) >> 12;
        s32 half = round >> 1;
        if (MATH_ABS(otherX - x) < half)
            return;
        if (otherX > half) {
            if (x < half)
                x += round;
        } else {
            if (x > half)
                x -= round;
        }
    }

    bool overlaps(const SpawnArea& other) const
    {
        return MATH_ABS(x - other.x) <= MATH_ABS(halfWidth + other.halfWidth)
            && MATH_ABS(y - other.y) <= MATH_ABS(halfHeight + other.halfHeight);
    }
};

// Not a stage of the width of one screen.
static inline bool wrapsWide()
{
    return Stage::hasSetting(STAGE_WRAP_AROUND) && Game::wrapX != FX32(256) - 1;
}

static inline bool isSpawnedAnywhere(const StageObject& object, const ObjectInfo& info)
{
    return (object.id == 298 && wrapsWide()) || (info.spawnSettings & StageEntity::ALWAYS_LOAD);
}

static inline void setObjectBox(StageView::Rect& box, const StageObject& object, const ObjectInfo& info)
{
    box.x = (object.x + info.boxX) * 16;
    box.y = (object.y + info.boxY) * 16;
    box.width = info.width * 16;
    box.height = info.height * 16;
}

void Stage::spawnObjects(u8 playerID, bool jumped)
{
    if (Game::flags & Game::FLAG_ALL_OBJECTS)
        spawnAllObjects(playerID);
    else if (jumped)
        spawnObjectsInCamera(playerID);
    else
        spawnFirstObjects(playerID);
}

void Stage::spawnObjectsInCamera(u8 playerID)
{
    u8 viewID = Game::getPlayer(playerID)->viewID;
    s32 count = viewObjectCounts[viewID];
    if (count == 0)
        return;
    SpawnArea area;
    area.setAroundCamera(playerID);
    const StageObject* object = viewObjects[viewID];
    u8* flags = &spawnFlags[viewObjectIndices[viewID]];
    u16* timer = &respawnTimers[viewObjectIndices[viewID]];
    u8 other = playerID ^ 1;

    for (s32 i = 0; i != count; i++, object++, flags++, timer++) {
        if (*flags & OBJECT_SPAWNED)
            continue;
        const ObjectInfo& info = objectInfos[object->id];
        bool spawn = object->id == 298 && wrapsWide();
        if (info.spawnSettings & StageEntity::ALWAYS_LOAD) {
            spawn = true;
        } else {
            SpawnArea box;
            box.setToObject(*object, info);
            if (area.overlaps(box))
                spawn = true;
            // It must not appear out of nowhere on the other player's screen.
            if (spawn && Game::getPlayerCount() == 2
                && !(Game::fader.fadingState[other] & (Fader::FADING_IN | Fader::FADING_OUT | Fader::FADED_OUT))
                && isObjectInCamera(*object, info, other))
                spawn = false;
        }
        if (spawn)
            spawnObject(*object, info, flags, timer, viewID, playerID);
    }
}

void Stage::spawnFirstObjects(u8 playerID)
{
    const StageObject* object = stageBlocks.objects;
    u8* flags = spawnFlags;
    u16* timer = respawnTimers;
    u8 playerViewID = Game::getPlayer(playerID)->viewID;
    SpawnArea area;
    area.setAroundCamera(playerID);
    u8 viewID = 0;                  // the game sets it only below: a start object gets the view of the one before

    for (; object->id != 0xFFFF; object++, flags++, timer++) {
        if (*flags & OBJECT_SPAWNED)
            continue;
        const ObjectInfo& info = objectInfos[object->id];
        u16 i = 0;
        while (startObjects[i] != 0xFFFF && startObjects[i] != object->id)
            i++;
        bool spawn = false;
        if (startObjects[i] != 0xFFFF) {
            spawn = true;
        } else {
            StageView::Rect rect;
            setObjectBox(rect, *object, info);
            viewID = StageView::getAt(rect);
            if (viewID == playerViewID) {
                if (isSpawnedAnywhere(*object, info)) {
                    spawn = true;
                } else {
                    SpawnArea box;
                    box.setToObject(*object, info);
                    if (hasSetting(STAGE_WRAP_AROUND) && Game::wrapType != Game::WRAP_STATIC)
                        box.wrapTowards(area.x);
                    spawn = area.overlaps(box);
                }
            }
        }
        if (spawn)
            spawnObject(*object, info, flags, timer, viewID, playerID);
    }
}

void Stage::spawnAllObjects(u8 playerID)
{
    const StageObject* object = stageBlocks.objects;
    u8* flags = spawnFlags;
    u16* timer = respawnTimers;
    for (; object->id != 0xFFFF; object++, flags++, timer++) {
        if (*flags & OBJECT_SPAWNED)
            continue;
        const ObjectInfo& info = objectInfos[object->id];
        StageView::Rect rect;
        setObjectBox(rect, *object, info);
        spawnObject(*object, info, flags, timer, StageView::getAt(rect), playerID);
    }
}

void Stage::updateObjects()
{
    if (spawningDisabled || Game::flags & Game::FLAG_NO_OBJECTS || Game::flags & Game::FLAG_ALL_OBJECTS)
        return;
    if (Game::getPlayerCount() == 1) {
        spawnObjectsAhead(Net::localAid);
        return;
    }
    updateRespawnTimers();
    spawnObjectsAhead(0);
    spawnObjectsAhead(1);
}

void Stage::spawnObjectsAhead(u8 playerID)
{
    s32 x = cameraX[playerID] >> 12;
    s32 y = cameraY[playerID] >> 12;
    s32 left = (x - MARGIN_LEFT) >> 4;
    s32 right = (x + (cameraWidth[playerID] >> 12) + MARGIN_RIGHT) >> 4;
    s32 top = (y - MARGIN_TOP) >> 4;
    s32 bottom = (y + (cameraHeight[playerID] >> 12) + MARGIN_BOTTOM) >> 4;
    if (wrapsWide()) {
        right &= Game::wrapX >> 16;
        left &= Game::wrapX >> 16;
    }

    SpawnEdge edge;
    edge.left = left;
    edge.right = right;
    edge.top = top;
    edge.bottom = bottom;
    if (cameraZoom[playerID] != lastCameraZoom[playerID]) {     // it may grow on all sides
        edge.x = left;
        edge.y = bottom;
        edge.sideX = SpawnEdge::SIDE_END;
        edge.sideY = SpawnEdge::SIDE_START;
        spawnObjectsAtEdge(edge, playerID, false);
        edge.x = right;
        edge.sideX = SpawnEdge::SIDE_START;
        spawnObjectsAtEdge(edge, playerID, false);
        edge.y = top;
        edge.sideY = SpawnEdge::SIDE_END;
        spawnObjectsAtEdge(edge, playerID, false);
    } else {
        s32 moveX = x - lastSpawnX[playerID];
        s32 moveY = y - lastSpawnY[playerID];
        edge.x = SpawnEdge::NOWHERE;        // the game leaves it undefined when the camera didn't move that way
        edge.y = SpawnEdge::NOWHERE;
        edge.sideX = SpawnEdge::SIDE_NONE;
        edge.sideY = SpawnEdge::SIDE_NONE;
        if (moveX > 0) {
            edge.x = right;
            edge.sideX = SpawnEdge::SIDE_START;
        } else if (moveX < 0) {
            edge.x = left;
            edge.sideX = SpawnEdge::SIDE_END;
        }
        if (moveY > 0) {
            edge.y = bottom;
            edge.sideY = SpawnEdge::SIDE_START;
        } else if (moveY < 0) {
            edge.y = top;
            edge.sideY = SpawnEdge::SIDE_END;
        }
        if (edge.x != lastSpawnEdgeX[playerID] || edge.y != lastSpawnEdgeY[playerID])
            spawnObjectsAtEdge(edge, playerID, true);
    }
    lastSpawnX[playerID] = x;
    lastSpawnY[playerID] = y;
    lastSpawnEdgeX[playerID] = edge.x;
    lastSpawnEdgeY[playerID] = edge.y;
}

void Stage::spawnObjectsAtEdge(const SpawnEdge& edge, u8 playerID, bool moved)
{
    u8 viewID = Game::getPlayer(playerID)->viewID;
    s32 count = viewObjectCounts[viewID];
    if (count == 0)
        return;
    const StageObject* object = viewObjects[viewID];
    u8* flags = &spawnFlags[viewObjectIndices[viewID]];
    u16* timer = &respawnTimers[viewObjectIndices[viewID]];
    u8 other = playerID ^ 1;

    for (s32 i = 0; i != count; i++, object++, flags++, timer++) {
        if (*flags & OBJECT_SPAWNED)
            continue;
        const ObjectInfo& info = objectInfos[object->id];
        s32 left = object->x + info.boxX;
        s32 top = object->y + info.boxY;
        s32 right = left + info.width;
        s32 bottom = top + info.height;
        if (wrapsWide()) {
            left &= Game::wrapX >> 16;
            right &= Game::wrapX >> 16;
        }
        s32 sideX = edge.sideX != SpawnEdge::SIDE_END ? left : right;
        s32 sideY = edge.sideY != SpawnEdge::SIDE_END ? top : bottom;
        bool inColumn = edge.right >= left && edge.left <= right;
        bool inRow = edge.bottom >= top && edge.top <= bottom;

        bool spawn = false;
        if (moved) {
            if (sideX == edge.x) {
                if (edge.sideX != SpawnEdge::SIDE_NONE)
                    spawn = (edge.sideX < 0 ? edge.right == left : edge.left == right) && inRow;
            } else if (sideY == edge.y) {
                if (edge.sideY != SpawnEdge::SIDE_NONE)
                    spawn = (edge.sideY < 0 ? edge.bottom == top : edge.top == bottom) && inColumn;
            }
        } else {
            spawn = (sideX == edge.x && inRow) || (sideY == edge.y && inColumn);
        }
        if (spawn && Game::getPlayerCount() == 2 && isObjectInCamera(*object, info, other))
            spawn = false;
        if (spawn)
            spawnObject(*object, info, flags, timer, viewID, playerID);
    }
}

bool Stage::isObjectInCamera(const StageObject& object, const ObjectInfo& info, u8 playerID)
{
    SpawnArea camera;
    camera.halfWidth = cameraWidth[playerID] >> 13;
    camera.halfHeight = cameraHeight[playerID] >> 13;
    camera.x = camera.halfWidth + (cameraX[playerID] >> 12);
    camera.y = camera.halfHeight + (cameraY[playerID] >> 12);
    SpawnArea box;
    box.setToObject(object, info);
    if (hasSetting(STAGE_WRAP_AROUND) && Game::wrapType != Game::WRAP_STATIC)
        box.wrapTowards(camera.x);
    return camera.overlaps(box);
}

StageEntity* Stage::spawnObject(const StageObject& object, const ObjectInfo& info, u8* flags, u16* respawnTimer,
                                u8 viewID, u8 playerID)
{
    if (objectIDTable[object.id] == OBJECT_NONE)
        return NULL;
    Vec3 position((object.x * 16 + info.x) << 12, -((object.y * 16 + info.y) << 12), FX32(128));
    spawningFlags = flags;
    eventData[0] = object.events[0];
    eventData[1] = object.events[1];
    spawningEvents = 0;
    if (eventData[0] != 0)
        spawningEvents |= 1ULL << (eventData[0] - 1);
    if (eventData[1] != 0)
        spawningEvents |= 1ULL << (eventData[1] - 1);

    Actor* actor = Actor::spawnActor(objectIDTable[object.id], object.settings, &position, NULL, NULL, NULL);
    if (actor == NULL)
        return NULL;
    StageEntity* entity = static_cast<StageEntity*>(actor);
    if (object.id >= FIRST_ENTITY_OBJECT) {
        entity->viewID = viewID;
        entity->objectSpawnFlags = flags;
        entity->objectRespawnTimer = respawnTimer;
        entity->events.first = eventData[0];
        entity->events.second = eventData[1];
        entity->eventMask = spawningEvents;
        setObjectInfo(*entity, info);
        entity->updateStateID = StageEntity::UPDATE_MAIN;
        entity->spawnPlayerID = playerID;
    }
    *flags |= OBJECT_SPAWNED;
    return entity;
}
