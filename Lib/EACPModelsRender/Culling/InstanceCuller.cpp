#include "InstanceCuller.h"

#include <algorithm>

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
                             Blocks::FrustumPlanes planes,
                             const DetailView& detail)
{
    if (hasView && view == viewProjection && viewPlanes == planes
        && viewDetail == detail)
        return;

    viewDetail = detail;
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
    everything.showAt(0);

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

        if (inView)
            everything.showAt(viewDetail.levelFor(
                *shape.primitive,
                Blocks::transformedSphere(
                    Blocks::boundingSphereOf(shape.primitive->bounds), worldMatrix),
                Blocks::largestAxisScale(worldMatrix)));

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
    auto visible = VisibleInstances {};
    visible.perLevel = byDetail.gather(localFrustum(view, worldMatrix, viewPlanes),
                                       viewDetail,
                                       worldMatrix,
                                       *shape.primitive,
                                       batch,
                                       gathered,
                                       localReachOf(worldMatrix, shape.slack));

    const auto& transforms = gathered.transforms;
    visible.count = transforms.size();
    visible.culled = gathered.numCulled;

    auto isOneLevel =
        std::ranges::find(visible.perLevel, visible.count) != visible.perLevel.end();

    if ((visible.culled == 0 && isOneLevel) || visible.count == 0)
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
    auto transforms = visible.transforms.value_or(GPU::BufferRange {});

    for (int level = 0; visible.any() && level < mostDetailLevels; ++level)
    {
        auto count = visible.perLevel[level];

        if (count == 0)
            continue;

        if (!visible.transforms.has_value())
            return drawPrimitive(pass, program, primitive, batch, level);

        transforms.bytes =
            static_cast<std::int64_t>(count)
            * static_cast<std::int64_t>(sizeof(Blocks::InstanceTransform));
        drawPrimitive(pass, program, primitive, transforms, count, level);
        transforms.offset += transforms.bytes;
    }
}
} // namespace EACPModels::Render
