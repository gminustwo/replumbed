#pragma once

// The parts of the NITRO-System's 3D library the game's code uses. Resources are read through its functions, so they
// only have names here.
#include "Nitro/Fx.hpp"

struct NNSG3dResMdl;
struct NNSG3dResTex;
struct NNSG3dResNodeInfo;
struct NNSG3dResMat;
struct NNSG3dResMatData;
struct NNSG3dAnmObj;
struct NNSG3dRS;

typedef void (*NNSG3dSbcCallBackFunc)(NNSG3dRS* state);

// What to draw a model with.
struct NNSG3dRenderObj {
    u32 flag;
    NNSG3dResMdl* resMdl;
    NNSG3dAnmObj* anmMat;
    void* funcBlendMat;
    NNSG3dAnmObj* anmJnt;
    void* funcBlendJnt;
    NNSG3dAnmObj* anmVis;
    void* funcBlendVis;
    NNSG3dSbcCallBackFunc cbFunc;
    u8 cbCmd;
    u8 cbTiming;
    u16 dummy_;
    void (*cbInitFunc)(NNSG3dRS* state);
    void* ptrUser;
    u8* ptrUserSbc;
    void* recJntAnm;
    void* recMatAnm;
    u32 hintMatAnmExist[6];         // bits, by material
};
CHECK_SIZEOF(NNSG3dRenderObj, 0x54);
