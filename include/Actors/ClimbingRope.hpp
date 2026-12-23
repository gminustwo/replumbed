#pragma once

#include "Game/StageEntity.hpp"
#include "Graphics/CurveStrip.hpp"
#include "Physics/Pendulum.hpp"

// A rope that hangs down, swings, and that players can climb. Object 0xC4 (ov107).
class ClimbingRope : public StageEntity {
public:
    enum { NODE_COUNT = HangingRopeStrip::NODE_COUNT, ANGLE_COUNT = 32 };

    HangingRopeStrip strip;
    RopePendulum pendulum;
    fx32 length;
    fx32 segmentLengths[RopePendulum::SEGMENT_COUNT];
    u32 unk730;
    s16 swingSpeed;                         // added to the swing's angle in every frame
    s16 swingWidth;                         // an angle: how far it turns from straight down
    s16 pushes[3];                          // what a player who holds it adds to the width: with the swing, against it, nothing
    s16 swingAngle;
    s16 angles[ANGLE_COUNT];                // of the last frames: the lower segments follow the first one
    u8 holderCount;
    u8 angleIndex;                          // where the next one goes
    u8 side;                                // bool: it swings back
    u8 updateID;

    ClimbingRope() {}
    virtual s32 onCreate();
    virtual s32 onDestroy();
    virtual s32 onRender();
    virtual void onCleanupResources();
    virtual bool onPrepareResources();
    virtual ~ClimbingRope() {}
    virtual bool updateMain();

    // What it looks like.
    virtual void setupStrip();
    virtual void setNode(const Vec2& node, s32 index);
    virtual void setNodeLength(fx32 length, s32 index);
    virtual void drawStrip(const Vec3& position, s32 nodeCount);
};
CHECK_SIZEOF(ClimbingRope, 0x784);
