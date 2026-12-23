#pragma once

// The parts of the DS SDK's fixed-point library the game's code uses.
#include "Types.hpp"

#define FX32(x) ((fx32)((x) * 4096))

struct VecFx32 {
    fx32 x;
    fx32 y;
    fx32 z;
};

struct VecFx16 {
    fx16 x;
    fx16 y;
    fx16 z;
};

struct MtxFx43 {
    fx32 m[4][3];
};

extern "C" {
extern const s16 FX_SinCosTable_[4096 * 2];     // sine and cosine in turns, 4096 steps to a full circle

fx32 FX_Div(fx32 numerator, fx32 denominator);
fx32 VEC_Mag(const VecFx32* v);
void VEC_Add(const VecFx32* a, const VecFx32* b, VecFx32* out);
void VEC_Subtract(const VecFx32* a, const VecFx32* b, VecFx32* out);
void VEC_Normalize(const VecFx32* v, VecFx32* out);
void VEC_CrossProduct(const VecFx32* a, const VecFx32* b, VecFx32* out);
void MTX_Concat43(const MtxFx43* a, const MtxFx43* b, MtxFx43* out);
void MTX_RotX43_(MtxFx43* m, fx32 sin, fx32 cos);
void MTX_RotY43_(MtxFx43* m, fx32 sin, fx32 cos);
void MTX_RotZ43_(MtxFx43* m, fx32 sin, fx32 cos);
void MTX_Scale43_(MtxFx43* m, fx32 x, fx32 y, fx32 z);
}

inline fx32 FX_Mul(fx32 a, fx32 b)
{
    return (fx32)(((fx64)a * b + 0x800) >> 12);
}

// Angles are 16 bits to a full circle.
inline fx16 FX_Sin(s16 angle)
{
    return FX_SinCosTable_[((u16)angle >> 4) * 2];
}

inline fx16 FX_Cos(s16 angle)
{
    return FX_SinCosTable_[((u16)angle >> 4) * 2 + 1];
}
