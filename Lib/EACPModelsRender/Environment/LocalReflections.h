#pragma once

#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// The direction to read a cube captured at origin.xyz along, for light that
// reaches `position` from `direction` (of length one): towards where the ray
// meets the walls of the box minimum.xyz to maximum.xyz (box projection).
//
// A position outside the box counts as the nearest one on it, and what its
// place shifts the lookup by fades with the distance to the box, at
// maximum.w per unit: from there on the cube is read along `direction`, as an
// environment infinitely far away. origin.w is 1, or 0 to read it so
// everywhere. The box must be finite, and hold the origin where origin.w is 1.
inline eacp::GPU::Float3 projectOntoRoom(const eacp::GPU::Float3& position,
                                         const eacp::GPU::Float3& direction,
                                         const eacp::GPU::Float4& origin,
                                         const eacp::GPU::Float4& minimum,
                                         const eacp::GPU::Float4& maximum)
{
    using namespace eacp::GPU;

    // Shorter components run along their walls and never meet them. The walls
    // the others leave through are never nearer than nearestWall, which keeps
    // the result's length above 0 for a ray leaving a point on its wall.
    constexpr auto parallel = 1e-5f;
    constexpr auto beyondAnyWall = 1e6f;
    constexpr auto nearestWall = 1e-3f;

    auto from = min(max(position, minimum.xyz()), maximum.xyz());
    auto toMinimum = minimum.xyz() - from;
    auto toMaximum = maximum.xyz() - from;

    auto distanceAlong =
        [&](const Float& along, const Float& toLow, const Float& toHigh)
    {
        auto isParallel = abs(along) < parallel;
        auto perUnit = 1.f / select(isParallel, 1.f, along);
        return select(
            isParallel, beyondAnyWall, max(toLow * perUnit, toHigh * perUnit));
    };

    auto toWall =
        max(min(min(distanceAlong(direction.x(), toMinimum.x(), toMaximum.x()),
                    distanceAlong(direction.y(), toMinimum.y(), toMaximum.y())),
                distanceAlong(direction.z(), toMinimum.z(), toMaximum.z())),
            nearestWall);

    auto outside = length(position - from);
    auto shifted = origin.w() * clamp(1.f - outside * maximum.w(), 0.f, 1.f);
    return (from - origin.xyz()) * shifted + direction * toWall;
}
} // namespace EACPModels::Render
