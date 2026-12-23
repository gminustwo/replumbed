// ov042
#include "Actors/BulletBill.hpp"
#include "Actors/Timer.hpp"
#include "Game/Game.hpp"
#include "Game/Stage.hpp"
#include "Graphics/Particle.hpp"
#include "Math/Matrix.hpp"
#include "Physics/PlatformMgr.hpp"
#include "Player/Player.hpp"
#include "Sound/SND.hpp"
#include "System/Cache.hpp"
#include "System/FS.hpp"

enum {
    FILE_MODEL = FS_EXT_FILE_ID(0x56F, 0xC70A),
    FILE_BANZAI_MODEL = 0x58B
};

#define STOMP_VELOCITY FX32(0.28125)
#define FLIGHT_Z FX32(192)                  // once it is out of its blaster

const s16 BulletBill::rotationsY[2] = { 0x4000, -0x4000 };
const s16 BulletBill::bulletRollSteps[2] = { 0x100, 0x200 };
const s16 BulletBill::bulletRollTargets[2] = { 0x1400, 0x1400 };
const fx32 BulletBill::targetVelocitiesX[2] = { FX32(1), FX32(-1) };
const fx32 BulletBill::velocitiesX[2] = { FX32(1), FX32(-1) };
const fx32 BulletBill::bulletSmokeOffsets[2] = { FX32(-8), FX32(8) };
const fx32 BulletBill::banzaiSmokeOffsets[2] = { FX32(-33), FX32(33) };
const u8 BulletBill::bulletRollSequence[ROLL_COUNT] = { 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0 };
const s16 BulletBill::rotationsX[8] = { -0x8000, 0, 0x4000, -0x4000, 0x2000, 0x6000, -0x6000, -0x2000 };
const fx32 BulletBill::banzaiPlatformPoints[2][4] = {
    { FX32(32), FX32(12), FX32(12), FX32(28) }, { FX32(-12), FX32(28), FX32(-32), FX32(12) }
};
const AcConfig BanzaiBill::acConfig = {
    { 0, 0, FX32(21), FX32(28) }, GROUP_BULLET, ATTACK_NONE, AC_PLAYERS, AC_ALL_ATTACKS, 0, damagePlayerCallback
};
const AcConfig BulletBill::acConfig = {
    { 0, 0, FX32(8), FX32(7) }, GROUP_BULLET, ATTACK_NONE, AC_PLAYERS, AC_ALL_ATTACKS, 0, damagePlayerCallback
};
// Slantwise two thirds as fast.
const fx32 BulletBill::rotatedVelocitiesX[8] = { FX32(1), FX32(-1), 0, 0, -0xAAA, 0xAAA, 0xAAA, -0xAAA };
const fx32 BulletBill::rotatedVelocitiesY[8] = { 0, 0, FX32(-1), FX32(1), -0xAAA, -0xAAA, 0xAAA, 0xAAA };

const BulletBill::StateFunction BulletBill::sMain = &BulletBill::mainState;

const ActorProfile BulletBill::profile = { construct, 0x1B, 0x26, loadResources };
const ActorProfile BanzaiBill::profile = { BanzaiBill::construct, 0xEE, 0x27, BanzaiBill::loadResources };
