#include "Nitro/Cp.hpp"
#include "Nitro/Fx.hpp"

#define ATAN_SHIFT 5                    // 0x20 from one entry of FX_AtanTable_ to the next

s32 FX_ModS32(s32 a, s32 b)
{
    CP_SetDiv32_32(a, b);
    CP_WaitDiv();
    return CP_GetDivRemainder32();
}

void FX_DivAsync(fx32 numerator, fx32 denominator)
{
    CP_SetDiv64_32((u64)(u32)numerator << 32, denominator);
}

fx32 FX_GetSqrtResult()
{
    CP_WaitSqrt();
    return (CP_GetSqrtResult32() + 0x200) >> 10;
}

void FX_SqrtAsync(fx32 value)
{
    if (value > 0)
        CP_SetSqrt64((u64)value << 32);
    else
        CP_SetSqrt64(0);
}

void FX_InvAsync(fx32 denominator)
{
    CP_SetDiv64_32((u64)FX32(1) << 32, denominator);
}

fx32 FX_GetDivResult()
{
    CP_WaitDiv();
    return (fx32)((fx64c)(CP_GetDivResult64() + 0x80000) >> 20);
}

fx64c FX_GetDivResultFx64c()
{
    CP_WaitDiv();
    return CP_GetDivResult64();
}

fx32 FX_InvSqrt(fx32 value)
{
    if (value <= 0)
        return 0;
    FX_InvAsync(value);
    FX_SqrtAsync(value);
    fx64c inverse = FX_GetDivResultFx64c();
    CP_WaitSqrt();
    // The root has 22 binary places here.
    return (fx32)((inverse * CP_GetSqrtResult32() + ((fx64)1 << 41)) >> 42);
}

fx32 FX_Sqrt(fx32 value)
{
    if (value <= 0)
        return 0;
    CP_SetSqrt64((u64)value << 32);
    return FX_GetSqrtResult();
}

fx32 FX_Inv(fx32 denominator)
{
    FX_InvAsync(denominator);
    return FX_GetDivResult();
}

fx64c FX_DivFx64c(fx32 numerator, fx32 denominator)
{
    FX_DivAsync(numerator, denominator);
    CP_WaitDiv();
    return CP_GetDivResult64();
}

fx32 FX_Div(fx32 numerator, fx32 denominator)
{
    FX_DivAsync(numerator, denominator);
    return FX_GetDivResult();
}

// The table covers an eighth of a circle: the angle is counted from the nearest axis, up or down.
u16 FX_Atan2Idx(fx32 y, fx32 x)
{
    fx32 opposite;
    fx32 adjacent;
    s32 axis;
    bool up;
    if (y > 0) {
        if (x > 0) {
            if (x > y) {
                opposite = y;
                adjacent = x;
                axis = 0;
                up = true;
            } else if (x < y) {
                opposite = x;
                adjacent = y;
                axis = 0x4000;
                up = false;
            } else
                return 0x2000;
        } else if (x < 0) {
            x = -x;
            if (x < y) {
                opposite = x;
                adjacent = y;
                axis = 0x4000;
                up = true;
            } else if (x > y) {
                opposite = y;
                adjacent = x;
                axis = 0x8000;
                up = false;
            } else
                return 0x6000;
        } else
            return 0x4000;
    } else if (y < 0) {
        y = -y;
        if (x < 0) {
            x = -x;
            if (x > y) {
                opposite = y;
                adjacent = x;
                axis = -0x8000;
                up = true;
            } else if (x < y) {
                opposite = x;
                adjacent = y;
                axis = -0x4000;
                up = false;
            } else
                return 0xA000;
        } else if (x > 0) {
            if (x < y) {
                opposite = x;
                adjacent = y;
                axis = -0x4000;
                up = true;
            } else if (x > y) {
                opposite = y;
                adjacent = x;
                axis = 0;
                up = false;
            } else
                return 0xE000;
        } else
            return 0xC000;
    } else
        return x >= 0 ? 0 : 0x8000;

    if (adjacent == 0)
        return 0;
    s16 angle = FX_AtanTable_[FX_Div(opposite, adjacent) >> ATAN_SHIFT];
    return up ? axis + angle : axis - angle;
}

void FX_Init()
{
}
