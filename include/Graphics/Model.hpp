#pragma once

#include "Math/Matrix.hpp"
#include "Math/Vec.hpp"
#include "Nitro/G3d.hpp"

// A 3D model ready to be drawn.
class ModelBase {
public:
    NNSG3dRenderObj renderObj;

    ModelBase();
    virtual ~ModelBase();
};
CHECK_SIZEOF(ModelBase, 0x58);

class Model : public ModelBase {
public:
    NNSG3dResMdl* data;
    void* texture;
    MtxFx43 matrix;                 // where it stands

    Model();
    virtual ~Model();
    virtual void null();
    virtual void render(const VecFx32* scale);
    virtual void render(const MtxFx43& transform, const VecFx32* scale);
    virtual void render();

    bool create(void* file, u32 modelID, u32 polygonID);
    void renderModel();
    void flush();

    bool getNodeMatrix(u32 node, MtxFx43* matrix);
    bool getNodePosition(u32 node, Vec3* position);
    bool restoreNodeMatrix(u32 node);
    const NNSG3dResNodeInfo* getNodeInfo();
    const NNSG3dResMat* getMaterialCollection();
    NNSG3dResMatData* getMaterialData(u32 index);
};
CHECK_SIZEOF(Model, 0x90);
