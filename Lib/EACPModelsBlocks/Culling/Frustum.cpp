#include "Frustum.h"

#include "../Program/VectorPacking.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
Vec4 normalisedPlane(const Vec4& plane)
{
    auto length =
        std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
    return length > 0.f ? plane * (1.f / length) : plane;
}

float distanceToPlane(const Vec4& plane, const Vec3& point)
{
    return plane.x * point.x + plane.y * point.y + plane.z * point.z + plane.w;
}
} // namespace

BoundingSphere boundingSphereOf(const Bounds& bounds)
{
    if (bounds.empty())
        return {};

    return {bounds.centre(), length(bounds.size()) * 0.5f};
}

float largestAxisScale(const Mat4& matrix)
{
    return std::max({length(matrix.column(0).xyz()),
                     length(matrix.column(1).xyz()),
                     length(matrix.column(2).xyz())});
}

BoundingSphere transformedSphere(const BoundingSphere& sphere, const Mat4& matrix)
{
    return {transformPoint(matrix, sphere.centre),
            sphere.radius * largestAxisScale(matrix)};
}

Frustum Frustum::fromViewProjection(const Mat4& viewProjection, FrustumPlanes planes)
{
    auto x = rowOf(viewProjection, 0);
    auto y = rowOf(viewProjection, 1);
    auto z = rowOf(viewProjection, 2);
    auto w = rowOf(viewProjection, 3);

    auto frustum = Frustum {};
    auto addPlane = [&](const Vec4& plane)
    { frustum.planes[frustum.numPlanes++] = normalisedPlane(plane); };

    addPlane(w + x);
    addPlane(w - x);
    addPlane(w + y);
    addPlane(w - y);

    if (planes == FrustumPlanes::SidesNearAndFar)
    {
        addPlane(z);
        addPlane(w - z);
    }

    return frustum;
}

bool Frustum::containsSphere(const Vec3& centre, float radius) const
{
    for (int index = 0; index < numPlanes; ++index)
        if (distanceToPlane(planes[index], centre) < -radius)
            return false;

    return true;
}

bool Frustum::containsSphere(const BoundingSphere& sphere) const
{
    return containsSphere(sphere.centre, sphere.radius);
}

bool Frustum::containsBox(const Bounds& bounds) const
{
    if (bounds.empty())
        return false;

    auto centre = bounds.centre();
    auto half = bounds.size() * 0.5f;

    for (int index = 0; index < numPlanes; ++index)
    {
        const auto& plane = planes[index];
        auto reach = std::abs(plane.x) * half.x + std::abs(plane.y) * half.y
                     + std::abs(plane.z) * half.z;

        if (distanceToPlane(plane, centre) < -reach)
            return false;
    }

    return true;
}
} // namespace EACPModels::Blocks
