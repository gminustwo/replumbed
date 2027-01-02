#include "Nitro/G3dInternal.hpp"
#include "PC/View.hpp"
#include "Entity/Scene.hpp"
#include "Game/Game.hpp"
#include "Game/StageEntity.hpp"
#include "Math/Matrix.hpp"
#include "Player/Player.hpp"
#include "Player/PlayerAnimations.hpp"

// Tells the program which model is drawn and where its joints are, so that it can draw another one there (PC/View.hpp). This goes
// to the geometry engine as a command that the DS does not have; the engine notes the position matrix that it has then.

enum { G3OP_MODEL = 0x0E };

enum ModelCommand {                         // below these: a joint's number, with PC_HIDDEN_JOINT or without
    MODEL_BEGIN = 0x80000000,               // the parameter: what is known of the DS's model, as one number
    MODEL_BEGIN_OWN,                        // PCModel
    MODEL_VARIANT,
    MODEL_MOTION,
    MODEL_TIME,
    MODEL_END,
    MODEL_HELD                              // actor guid, with PC_HELD_THROW for a one-handed throw
};

u32 PC_modelVariant;
static bool isTold;                         // the program is told about the model that is being drawn

static void send(u32 command, u32 parameter)
{
    u32 parameters[2] = { command, parameter };
    bool held = PC_tagHeld;
    PC_tagHeld = true;
    NNS_G3dGeBufferOP_N(G3OP_MODEL, parameters, 2);
    PC_tagHeld = held;
}

static void addTo(u32& key, u32 value)
{
    key = (key ^ value) * 0x01000193;
    key ^= key >> 15;
}

// tools/models/nsbmd.py has the same: from the model's size, what the library knows of it and its textures' names.
static u32 keyOf(const NNSG3dResMdl* model)
{
    u32 key = 0x811C9DC5;
    addTo(key, model->size);
    const u32* info = (const u32*)&model->info;
    for (u32 i = 0; i < sizeof(model->info) / 4; i++)
        addTo(key, info[i]);
    const NNSG3dResMat* materials = NNS_G3dGetMat(model);
    const NNSG3dResDict* textures = (const NNSG3dResDict*)((const u8*)materials + materials->ofsDictTexToMatList);
    const u32* names = (const u32*)((const u8*)textures + textures->sizeDictBlk) - textures->numEntry * 4;
    for (u32 i = 0; i < textures->numEntry * 4u; i++)
        addTo(key, names[i]);
    return key;
}

static void sendVariant()
{
    if (PC_modelVariant != 0)
        send(MODEL_VARIANT, PC_modelVariant);
    PC_modelVariant = 0;
}

// Link the body to the actor, even if they are drawn in a different order or from different packs.
static u32 heldObject(const NNSG3dRenderObj* object)
{
    if (Scene::currentSceneID != SCENE_STAGE || object->resMdl->info.numNode != 16)
        return 0;
    for (s32 i = 0; i < Game::PLAYER_MAX; i++) {
        Player* player = Game::getPlayer(i);
        if (!player || !(player->subActionFlag & PlayerBase::SUB_ACTION_CARRYING)
            || &player->model.getBody()->renderObj != object)
            continue;
        StageActor* actor = player->linkedActor;
        if (!actor || actor->actorType != ACTOR_STAGE_ENTITY)
            return 0;
        StageEntity* entity = static_cast<StageEntity*>(actor);
        if (entity->updateStateID != StageEntity::UPDATE_CARRIED || entity->carriedAction & StageEntity::CARRIED_RELEASE)
            return 0;
        if (player->animID == ANIM_CARRY_START)
            return 0;
        if (player->animID == ANIM_CARRY_WAIT || player->animID == ANIM_CARRY_WALK) {
            if (const u16 frames = player->model.getAnimationFrameCount()) {
                send(MODEL_MOTION, player->animID == ANIM_CARRY_WAIT ? PCCarry::Wait : PCCarry::Walk);
                send(MODEL_TIME, player->model.getFullAnimationFrame() / frames);
            }
        }
        const u32 held = entity->guid | (player->animID == ANIM_CARRY_THROW ? PC_HELD_THROW : 0);
        switch (entity->id) {
        case 0x5E: case 0x5F:               // Koopa and Paratroopa
            return PC_hasModel(PC_MODEL_SHELL) ? held : 0;
        case 0x23:                          // Bob-omb
        case 0xED:                          // Trampoline
        case 0x36:                          // Buzzy Beetle
        case 0x28: case 0x7B:               // Spiny
            return held;
        }
    }
    return 0;
}

void PC_beginModel(const NNSG3dRenderObj* object)
{
    isTold = PC_value(PC_MODELS) < 0
             && !(object->flag & (NNS_G3D_RENDEROBJ_FLAG_NOGECMD | NNS_G3D_RENDEROBJ_FLAG_SKIP_SBC_DRAW));
    if (!isTold) {
        PC_modelVariant = 0;
        return;
    }
    if (PC_modelVariant == 0)
        PC_modelVariant = PC_playerLook(object->resMdl);
    if (PC_modelVariant == 0 && object->anmMat)
        PC_modelVariant = PC_patternLook(object->anmMat);
    send(MODEL_BEGIN, keyOf(object->resMdl));
    sendVariant();
    if (u32 held = heldObject(object))
        send(MODEL_HELD, held);
}

void PC_sendJoint(u32 node)
{
    if (isTold)
        send(node, 0);
}

void PC_endModel()
{
    if (isTold)
        send(MODEL_END, 0);
    isTold = false;
}

bool PC_hasModel(u32 model)
{
    return PC_value(PC_MODELS) >> model & 1;
}

void PC_drawModel(u32 model, const MtxFx43& matrix, const VecFx32* scale, u32 motion, fx32 time)
{
    NNS_G3dGlbSetBaseRot((const MtxFx33*)&matrix);
    NNS_G3dGlbSetBaseTrans((const VecFx32*)matrix.m[3]);
    if (scale != NULL)
        NNS_G3dGlbSetBaseScale(scale);
    NNS_G3dGlbFlushP();
    PC_tag3D(PC_owner, model);
    send(MODEL_BEGIN_OWN, model);
    sendVariant();
    send(MODEL_MOTION, motion);
    send(MODEL_TIME, time);
    send(MODEL_END, 0);
}

void PC_drawInstead(const PCPicture& picture, u32 model, u32 motion, fx32 time)
{
    u32 variant = PC_modelVariant;
    MtxFx43 matrix;
    MTX::setTranslation(matrix, picture.place.x, picture.place.y + picture.pivotY, picture.place.z);
    MTX::rotateZ(matrix, -picture.angle);               // a picture turns to the right
    MTX::translate(matrix, 0, -picture.pivotY, 0);
    MTX::rotateY(matrix, picture.turn);
    if (picture.tilt != 0)
        MTX::rotateX(matrix, picture.tilt);
    PC_drawModel(model, matrix, &picture.scale, motion, time);
    if (Game::wrapType != Game::WRAP_STATIC)
        return;
    fx32 x = picture.place.x & Game::wrapX;             // as the pictures: also at the other edge
    if (x >= FX32(16) && x <= FX32(240))
        return;
    matrix.m[3][0] += x < FX32(16) ? FX32(256) : -FX32(256);
    PC_modelVariant = variant;
    PC_drawModel(model, matrix, &picture.scale, motion, time);
}

s16 PC_turnBetween(s16 from, s16 to, s32 step, s32 steps)
{
    if (step >= steps)
        return to;
    return from + (to - from) * step / steps;
}
