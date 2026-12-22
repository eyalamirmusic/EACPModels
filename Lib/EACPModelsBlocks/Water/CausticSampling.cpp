#include "CausticSampling.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
// World units over which the mirrored light ends at the water's edge.
constexpr auto edgeFade = 0.12f;

// Even light at the surface, the nearer layer's at `near`, the farther's from
// `far` on.
Float blendLayers(const Float& nearLight,
                  const Float& farLight,
                  const Float& distance,
                  const Float& near,
                  const Float& far)
{
    auto rising = 1.f + (nearLight - 1.f) * clamp(distance / near, 0.f, 1.f);
    auto beyond = clamp((distance - near) / (far - near), 0.f, 1.f);
    return mix(rising, farLight, beyond);
}

Float2 onPlan(const Float3& world)
{
    return float2(world.x(), world.z());
}
} // namespace

Bool CausticUniforms::isUnder(const Float3& world) const
{
    // A cell of slack takes in the walls, which stand on the very edge.
    auto cell = (onPlan(world) - placement.xy()) * placement.zw();
    return grid.w() > 0.5f && world.y() < grid.z() && cell.x() > -1.f
           && cell.y() > -1.f && cell.x() < grid.x() + 1.f
           && cell.y() < grid.y() + 1.f;
}

Bool CausticUniforms::isOver(const Float3& world) const
{
    return grid.w() > 0.5f && world.y() > grid.z() && mirror.w() > 0.f;
}

Float4 CausticUniforms::layersAt(const InputBuffer& map, const Float2& surface) const
{
    auto last = grid.xy() - 1.f;
    auto cell = (surface - placement.xy()) * placement.zw() - 0.5f;
    auto held = min(max(cell, 0.f), last);
    auto first = floor(held);
    auto next = min(first + 1.f, last);
    auto share = held - first;
    auto start = toUInt(look.z());
    auto at = [&](const Float& x, const Float& z)
    { return map.read4(start + toUInt(z) * toUInt(grid.x()) + toUInt(x)); };
    return mix(mix(at(first.x(), first.y()), at(next.x(), first.y()), share.x()),
               mix(at(first.x(), next.y()), at(next.x(), next.y()), share.x()),
               share.y());
}

Float CausticUniforms::lightBelow(const InputBuffer& map, const Float3& world) const
{
    auto depth = max(grid.z() - world.y(), 0.f);
    auto light = layersAt(map, onPlan(world) - drift.xy() * depth);
    auto gathered = blendLayers(light.x(), light.y(), depth, layers.x(), layers.y());
    return max(1.f + (gathered - 1.f) * (look.x() * presence()), 0.f);
}

Float3 CausticUniforms::transmittance(const Float3& world) const
{
    auto depth = max(grid.z() - world.y(), 0.f);
    return exp(-medium.xyz() * (depth * medium.w()));
}

Float3 CausticUniforms::slantTransmittance(const Float3& world) const
{
    auto depth = max(grid.z() - world.y(), 0.f);
    return exp(-medium.xyz() * (depth * (medium.w() - 1.f) * presence()));
}

Float3 CausticUniforms::mirroredFrom(const Float3& world) const
{
    auto from = onPlan(world) - drift.zw() * max(world.y() - grid.z(), 0.f);
    return float3(from.x(), grid.z(), from.y());
}

Float CausticUniforms::lightAbove(const InputBuffer& map, const Float3& world) const
{
    auto height = max(world.y() - grid.z(), 0.f);
    auto from = onPlan(mirroredFrom(world));
    auto low = from - placement.xy();
    auto high = grid.xy() / placement.zw() - low;
    auto inside = min(min(low.x(), low.y()), min(high.x(), high.y()));
    auto light = layersAt(map, from);
    auto gathered =
        blendLayers(light.z(), light.w(), height, layers.z(), layers.w());
    auto shown = max(1.f + (gathered - 1.f) * look.x(), 0.f);
    auto way = height / max(-mirror.y(), 1e-3f);
    return shown * mirror.w() * presence() * smoothstep(0.f, edgeFade, inside)
           * exp(-way / look.y());
}
} // namespace EACPModels::Blocks
