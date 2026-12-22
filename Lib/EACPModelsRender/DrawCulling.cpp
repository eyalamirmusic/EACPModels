#include "DrawCulling.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
Blocks::Frustum localFrustum(const Mat4& viewProjection,
                             const Mat4& worldMatrix,
                             Blocks::FrustumPlanes planes)
{
    return Blocks::Frustum::fromViewProjection(viewProjection * worldMatrix, planes);
}

float localReachOf(const Mat4& worldMatrix, float worldReach)
{
    if (worldReach <= 0.f)
        return 0.f;

    auto toLocal = worldMatrix.inverted();
    auto squares = 0.f;

    for (int axis = 0; axis < 3; ++axis)
    {
        auto column = toLocal.column(axis);
        squares += column.x * column.x + column.y * column.y + column.z * column.z;
    }

    return worldReach * std::sqrt(squares);
}

bool staysInsideBounds(const GpuPrimitive& primitive, bool skinned)
{
    return !skinned && primitive.morphTargetCount == 0 && !primitive.bounds.empty();
}

bool isDrawInView(const Blocks::Frustum& frustum,
                  const GpuPrimitive& primitive,
                  bool skinned,
                  float reach)
{
    if (!staysInsideBounds(primitive, skinned))
        return true;

    auto margin = Vec3 {reach, reach, reach};
    auto bounds = primitive.bounds;
    bounds.minimum = bounds.minimum - margin;
    bounds.maximum = bounds.maximum + margin;
    return frustum.containsBox(bounds);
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
                           GatheredTransforms& gathered,
                           float reach)
{
    gathered.clear();
    auto culls = staysInsideBounds(primitive, skinned);
    auto sphere = Blocks::boundingSphereOf(primitive.bounds);
    const auto& placed = batch.placements.instancesOf(0);

    for (int i = 0; i < placed.transforms.size(); ++i)
    {
        auto centre = transformPoint(batch.matrices[i], sphere.centre);
        auto radius = sphere.radius * placed.boundingScales[i] + reach;

        if (culls && !frustum.containsSphere(centre, radius))
            ++gathered.numCulled;
        else
            gathered.transforms.add(placed.transforms[i]);
    }
}
} // namespace EACPModels::Render
