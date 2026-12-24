#pragma once

#include "../DrawCulling.h"

#include <map>
#include <utility>

namespace EACPModels::Render
{
// One draw as a view tests it: the primitive whose bounds hold what it draws
// before worldMatrix (and a batch's own matrices) place it, null where a pose
// or a morph may carry it anywhere, and how far, in world units, it may move
// from there.
struct CullingShape
{
    static CullingShape
        of(const GpuMesh& mesh, const GpuPrimitive& primitive, bool skinned);

    const GpuPrimitive* primitive = nullptr;
    float slack = 0.f;
};

// Leaves out of a pass the draws, and of an instanced draw the instances,
// that lie wholly outside its view, and the draws that have shrunk to nothing
// (DrawCulling.h), and chooses what is left its level of detail.
class InstanceCuller
{
public:
    // Once a frame, before its first setView; until that, all that has not
    // vanished is visible.
    void beginFrame();

    // The passes of one frame through the same view share what it finds.
    void setView(const Mat4& viewProjection,
                 Blocks::FrustumPlanes planes,
                 const DetailView& detail = {});

    VisibleInstances visibleOf(const CullingShape& shape,
                               const Mat4& worldMatrix,
                               const InstanceBatch* batch);

private:
    using DrawKey = std::pair<const InstanceBatch*, const GpuPrimitive*>;

    struct Found
    {
        float slack = 0.f;
        VisibleInstances visible;
    };

    VisibleInstances gather(const CullingShape& shape,
                            const Mat4& worldMatrix,
                            const InstanceBatch& batch);

    Mat4 view;
    Blocks::FrustumPlanes viewPlanes = Blocks::FrustumPlanes::Sides;
    DetailView viewDetail;
    bool hasView = false;
    DetailedGathering byDetail;
    std::map<DrawKey, Found> foundThisView;
    GatheredTransforms gathered;
    OwningPointer<GPU::StreamingBuffers> stream;
};

// drawPrimitive for the part of the batch a view sees.
void drawVisible(GPU::RenderPass& pass,
                 GPU::ShaderProgram& program,
                 const GpuPrimitive& primitive,
                 const InstanceBatch* batch,
                 const VisibleInstances& visible);
} // namespace EACPModels::Render
