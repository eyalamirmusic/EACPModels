#include "RainOnGlass.h"

#include <algorithm>

namespace EACPModels::Blocks
{
RainOnGlassValues
    rainOnGlassValues(const RainOnGlass& rain, float timeSeconds, bool applies)
{
    auto on = rain.enabled && applies;
    auto size = std::max(rain.dropletSize, 1e-5f);
    auto coverage = on ? std::clamp(rain.coverage, 0.f, 1.f) : 0.f;
    auto tilt = on && coverage > 0.f ? std::max(rain.tilt, 0.f) : 0.f;
    auto down =
        length(rain.down) > 1e-6f ? normalize(rain.down) : Vec3 {0.f, -1.f, 0.f};

    return {Vec4 {coverage, 1.f / size, rain.runSpeed / size, timeSeconds},
            Vec4 {down.x, down.y, down.z, tilt}};
}

namespace Shading
{
using namespace eacp::GPU;

namespace
{
constexpr float columnWidth = 4.f;
constexpr float runPeriod = 10.f;
constexpr float trailLength = 6.f;
constexpr float beadLifeRate = 0.15f;

template <typename Y, typename Z>
Float hashOf(const Float& x, const Y& y, const Z& z)
{
    auto p = fract(float3(x, y, z) * 0.1031f);
    p = p + dot(p, float3(p.y(), p.z(), p.x()) + 33.33f);
    return fract((p.x() + p.y()) * p.z());
}

Float2 domeSlope(const Float2& offset, const Float& radius)
{
    return offset * (-2.f / max(radius, 1e-3f));
}

struct Water
{
    Bool inside;
    Float2 slope;
};

Water beadAt(const Float2& position, const Float& coverage, const Float& timeSeconds)
{
    auto cell = floor(position);
    auto local = fract(position);
    auto phase = timeSeconds * beadLifeRate + hashOf(cell.x(), cell.y(), 91.7f);
    auto life = floor(phase);
    auto age = fract(phase);

    auto chance = hashOf(cell.x(), cell.y(), life);
    auto centreX = hashOf(cell.x() + 17.3f, cell.y(), life);
    auto centreY = hashOf(cell.x(), cell.y() + 29.1f, life);
    auto growth = smoothstep(0.f, 0.2f, age) * (1.f - smoothstep(0.8f, 1.f, age));
    auto radius = (0.14f + 0.18f * centreY * centreX) * growth;

    auto offset = local - float2(centreX * 0.5f + 0.25f, centreY * 0.5f + 0.25f);
    auto inside = chance < coverage && dot(offset, offset) < radius * radius;
    return {inside, domeSlope(offset, radius)};
}

struct Runner
{
    Water drop;
    Water trail;
    Bool wipes;
};

Runner runnerAt(const Float2& position,
                const Float& coverage,
                const Float& runCells,
                const Float& timeSeconds)
{
    auto column = floor(position.x() / columnWidth);
    auto chance = hashOf(column, 3.7f, 11.1f);
    auto pace = hashOf(column, 5.3f, 2.9f);
    auto runs = chance < coverage * 0.6f;

    auto head = pace * runPeriod * 7.f + timeSeconds * runCells * (0.6f + pace);
    auto along =
        (fract((position.y() - head) / runPeriod + 0.5f) - 0.5f) * runPeriod;
    auto centre = (column + 0.5f) * columnWidth
                  + sin(position.y() * 0.45f + chance * 6.283f) * 0.8f;
    auto across = position.x() - centre;

    constexpr auto dropRadius = 0.55f;
    auto squeezed = float2(across, along * 0.75f);
    auto inDrop = runs && dot(squeezed, squeezed) < dropRadius * dropRadius;
    auto dropSlope = float2(across, along * 0.5625f) * (-2.f / dropRadius);

    auto behind = min(max(-along / trailLength, 0.f), 1.f);
    auto trailRadius = (1.f - behind) * 0.2f + 0.03f;
    auto beadAlong = (fract(position.y() * 0.9f + chance * 5.f) - 0.5f) / 0.9f;
    auto trailOffset = float2(across, beadAlong);
    auto inTrail = runs && along < 0.f && along > -trailLength
                   && dot(trailOffset, trailOffset) < trailRadius * trailRadius;

    auto wipes = runs && along < 0.6f && along > -trailLength && abs(across) < 0.9f;

    return {
        {inDrop, dropSlope}, {inTrail, domeSlope(trailOffset, trailRadius)}, wipes};
}
} // namespace

Float2 rainSlope(const Float2& cellPosition,
                 const Float& coverage,
                 const Float& runCells,
                 const Float& timeSeconds)
{
    auto bead = beadAt(cellPosition, coverage, timeSeconds);
    auto runner = runnerAt(cellPosition, coverage, runCells, timeSeconds);
    auto flat = cellPosition * 0.f;

    auto beadKept = bead.inside && !runner.wipes;
    auto slope = select(beadKept, bead.slope, flat);
    slope = select(runner.trail.inside, runner.trail.slope, slope);
    return select(runner.drop.inside, runner.drop.slope, slope);
}
} // namespace Shading

GPU::Float2 RainOnGlassUniforms::rainCellPosition(const GPU::Float3& normal,
                                                  const GPU::Float3& offset) const
{
    using namespace eacp::GPU;

    auto gravity = shape.xyz();
    auto level = normalize(select(abs(gravity.y()) < 0.9f,
                                  float3(-gravity.z(), 0.f, gravity.x()),
                                  float3(0.f, gravity.z(), -gravity.y())));
    auto otherLevel = cross(gravity, level);

    auto facesLevel = abs(dot(normal, level)) > abs(dot(normal, otherLevel));
    auto across = select(facesLevel, otherLevel, level);
    auto isFlat = abs(dot(normal, gravity)) > 0.7f;

    return float2(select(isFlat, dot(offset, level), dot(offset, across)),
                  select(isFlat, dot(offset, otherLevel), dot(offset, gravity)));
}

GPU::Float3 RainOnGlassUniforms::bend(const GPU::Float3& normal,
                                      const GPU::Float3& world,
                                      const GPU::Float3& origin) const
{
    using namespace eacp::GPU;

    auto gravity = shape.xyz();
    auto along = gravity - normal * dot(gravity, normal);
    auto fallback = float3(-normal.x() * normal.z(),
                           -normal.y() * normal.z(),
                           1.f - normal.z() * normal.z());
    auto downhill = normalize(select(dot(along, along) > 1e-3f, along, fallback));
    auto side = cross(normal, downhill);

    auto cellPosition = rainCellPosition(normal, world - origin) * parameters.y();
    auto slope = Shading::rainSlope(
        cellPosition, parameters.x(), parameters.z(), parameters.w());

    return normalize(normal - (side * slope.x() + downhill * slope.y()) * shape.w());
}
} // namespace EACPModels::Blocks
