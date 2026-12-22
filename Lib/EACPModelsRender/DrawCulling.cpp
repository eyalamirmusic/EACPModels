#include "DrawCulling.h"

#include <algorithm>

namespace EACPModels::Render
{
Blocks::Frustum localFrustum(const Mat4& viewProjection, const Mat4& worldMatrix)
{
    return Blocks::Frustum::fromViewProjection(
        viewProjection * worldMatrix, Blocks::FrustumPlanes::SidesNearAndFar);
}

bool staysInsideBounds(const GpuPrimitive& primitive, bool skinned)
{
    return !skinned && primitive.morphTargetCount == 0 && !primitive.bounds.empty();
}

bool isDrawInView(const Blocks::Frustum& frustum,
                  const GpuPrimitive& primitive,
                  bool skinned)
{
    return !staysInsideBounds(primitive, skinned)
           || frustum.containsBox(primitive.bounds);
}

bool isVanished(const GpuPrimitive& primitive,
                bool skinned,
                const Mat4& worldMatrix,
                const InstanceBatch* batch)
{
    if (!staysInsideBounds(primitive, skinned))
        return false;

    auto diagonal = length(primitive.bounds.size());
    auto vanishesAt = [diagonal](const Mat4& matrix)
    {
        auto scale = Blocks::largestAxisScale(matrix);
        return scale <= vanishedScale && diagonal * scale <= vanishedSize;
    };

    if (batch == nullptr)
        return vanishesAt(worldMatrix);

    return std::all_of(batch->matrices.begin(),
                       batch->matrices.end(),
                       [&](const Mat4& local)
                       { return vanishesAt(worldMatrix * local); });
}

void gatherInstancesInView(const Blocks::Frustum& frustum,
                           const GpuPrimitive& primitive,
                           bool skinned,
                           const InstanceBatch& batch,
                           GatheredTransforms& gathered)
{
    auto sphere = Blocks::boundingSphereOf(primitive.bounds);
    const auto* cullWith =
        staysInsideBounds(primitive, skinned) ? &frustum : nullptr;

    Blocks::gatherVisibleInstances(batch.placements,
                                   Span<const Blocks::BoundingSphere>(&sphere, 1),
                                   cullWith,
                                   Blocks::InstanceData::TransformsOnly,
                                   gathered);
}
} // namespace EACPModels::Render
