#pragma once

#include "Nitro/Fx.hpp"

namespace Minigame {

// ov127: the camera of a scene with a 3D picture.
class Camera {
public:
    MtxFx43 view;
    MtxFx43 unk30;
    MtxFx44 projection;
    VecFx32 target;
    VecFx32 position;
    VecFx32 up;                         // y at first
    s16 halfFieldOfView;                // vertical, an angle

    Camera();
    void apply();                       // to the 3D hardware and the graphics system
};
CHECK_SIZEOF(Camera, 0xC8);

}
