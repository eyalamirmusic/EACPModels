#include "InstanceCuller.h"

namespace EACPModels::Render
{
CullingShape CullingShape::of(const GpuMesh& mesh,
                              const GpuPrimitive& primitive,
                              bool skinned)
{
    auto shape = CullingShape {};

    if (!mesh.bounds.empty() && staysInsideBounds(primitive, skinned))
        shape.primitive = &primitive;

    return shape;
}

void InstanceCuller::beginFrame()
{
    hasView = false;
}

void InstanceCuller::setView(const Mat4& viewProjection,
                             Blocks::FrustumPlanes planes)
{
    if (hasView && view == viewProjection && viewPlanes == planes)
        return;

    hasView = true;
    view = viewProjection;
    viewPlanes = planes;
    foundThisView.clear();
}

VisibleInstances InstanceCuller::visibleOf(const CullingShape& shape,
                                           const Mat4& worldMatrix,
                                           const InstanceBatch* batch)
{
    auto everything = VisibleInstances {};
    everything.count = batch != nullptr ? batch->count() : 1;

    if (shape.primitive == nullptr)
        return everything;

    if (isVanished(*shape.primitive, false, worldMatrix, batch))
    {
        everything.culled = everything.count;
        everything.count = 0;
        return everything;
    }

    if (!hasView)
        return everything;

    if (batch == nullptr)
    {
        auto inView = isDrawInView(localFrustum(view, worldMatrix, viewPlanes),
                                   *shape.primitive,
                                   false,
                                   localReachOf(worldMatrix, shape.slack));
        everything.count = inView ? 1 : 0;
        everything.culled = inView ? 0 : 1;
        return everything;
    }

    auto key = DrawKey {batch, shape.primitive};
    auto known = foundThisView.find(key);

    if (known != foundThisView.end() && known->second.slack >= shape.slack)
        return known->second.visible;

    auto visible = gather(shape, worldMatrix, *batch);
    foundThisView[key] = {shape.slack, visible};
    return visible;
}

VisibleInstances InstanceCuller::gather(const CullingShape& shape,
                                        const Mat4& worldMatrix,
                                        const InstanceBatch& batch)
{
    gatherInstancesInView(localFrustum(view, worldMatrix, viewPlanes),
                          *shape.primitive,
                          false,
                          batch,
                          gathered,
                          localReachOf(worldMatrix, shape.slack));

    const auto& transforms = gathered.transforms;
    auto visible = VisibleInstances {};
    visible.count = transforms.size();
    visible.culled = gathered.numCulled;

    if (visible.culled == 0 || visible.count == 0)
        return visible;

    if (!stream)
        stream = makeOwned<GPU::StreamingBuffers>(GPU::BufferUsage::Vertex);

    auto bytes = static_cast<std::int64_t>(transforms.size())
                 * static_cast<std::int64_t>(sizeof(Blocks::InstanceTransform));
    visible.transforms = stream->write(transforms.data(), bytes);
    return visible;
}

void drawVisible(GPU::RenderPass& pass,
                 GPU::ShaderProgram& program,
                 const GpuPrimitive& primitive,
                 const InstanceBatch* batch,
                 const VisibleInstances& visible)
{
    if (!visible.any())
        return;

    if (visible.transforms.has_value())
        drawPrimitive(pass, program, primitive, *visible.transforms, visible.count);
    else
        drawPrimitive(pass, program, primitive, batch);
}
} // namespace EACPModels::Render
