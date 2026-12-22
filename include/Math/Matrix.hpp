#pragma once

#include "Nitro/Fx.hpp"

namespace MTX {

// Make a matrix.
void setRotationX(MtxFx43& m, s16 angle);
void setRotationY(MtxFx43& m, s16 angle);
void setRotationZ(MtxFx43& m, s16 angle);
void setRotation(MtxFx43& m, s16 x, s16 y, s16 z);
void setTranslation(MtxFx43& m, fx32 x, fx32 y, fx32 z);

// Apply to a matrix, before what it already does.
void rotateX(MtxFx43& m, s16 angle);
void rotateY(MtxFx43& m, s16 angle);
void rotateZ(MtxFx43& m, s16 angle);
void rotate(MtxFx43& m, s16 x, s16 y, s16 z);               // y, then x, then z
void rotateReversed(MtxFx43& m, s16 x, s16 y, s16 z);       // z, then y, then x
void scale(MtxFx43& m, fx32 x, fx32 y, fx32 z);
void translate(MtxFx43& m, fx32 x, fx32 y, fx32 z);

}
