#include "CausticKernels.h"

#include "WaterOptics.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto layerCount = static_cast<unsigned>(causticLayers);

// Light mirrored or bent flatter than this would land out of sight.
constexpr auto flattestWay = 0.12f;

// Folded back at the walls, so the pool keeps all of its light.
Float foldedInto(const Float& cell, const Float& count)
{
    auto folded = count - abs(count - abs(cell));
    return clamp(folded, 0.f, count);
}

Float2 driftOf(const Float3& direction)
{
    return float2(direction.x(), direction.z())
           / max(abs(direction.y()), flattestWay);
}
} // namespace

void CausticClearKernel::define()
{
    auto p = threadPosition();
    auto cell = (p.y * gridWidth() + p.x) * layerCount;

    for (unsigned layer = 0; layer < layerCount; ++layer)
        write(photons, cell + layer, 0u);
}

void CausticPhotonKernel::define()
{
    auto p = threadPosition();
    auto spacing = placement.zw() / static_cast<float>(causticPhotonsPerSide);
    auto position =
        placement.xy() + (float2(toFloat(p.x), toFloat(p.y)) + 0.5f) * spacing;

    auto none = spacing.x() * 0.f;
    auto rippled = var(spacing * 0.f);
    auto height = var(none);
    auto readRipples = [&]
    {
        auto ripple = sampleRipples(ripples.lookup(), position);
        rippled = ripple.slope * sun.w();
        height = ripple.height;
    };
    ifThen(ripplesCover(ripples.lookup(), position), readRipples);

    // Waves shorter than a few cells would only add grain.
    auto waves = wind.sampleAt(position,
                               float2(placement.z() * 2.f, none),
                               float2(none, placement.w() * 2.f));
    auto slope = rippled.get() + waves.slope;
    auto normal = normalize(float3(-slope.x(), 1.f, -slope.y()));
    auto travel = sun.xyz();

    // The light a photon carries: the sun's flux through its share of the
    // surface, tilted as it is there.
    auto caught =
        max(-dot(normal, travel), 0.f) / (normal.y() * max(-travel.y(), 1e-3f));

    auto bent = driftOf(refract(travel, normal, 1.f / waterRefractiveIndex));
    auto mirrored = driftOf(reflect(travel, normal));

    auto land = [&](unsigned layer, const Float2& moved)
    {
        auto at = (position + moved - placement.xy()) / placement.zw();
        auto x = foldedInto(at.x(), grid.x()) - 0.5f;
        auto z = foldedInto(at.y(), grid.y()) - 0.5f;
        auto firstX = floor(x);
        auto firstZ = floor(z);
        auto shareX = x - firstX;
        auto shareZ = z - firstZ;

        for (int corner = 0; corner < 4; ++corner)
        {
            auto right = corner % 2 == 1;
            auto front = corner / 2 == 1;
            auto cellX = clamp(firstX + (right ? 1.f : 0.f), 0.f, grid.x() - 1.f);
            auto cellZ = clamp(firstZ + (front ? 1.f : 0.f), 0.f, grid.y() - 1.f);
            auto share =
                (right ? shareX : 1.f - shareX) * (front ? shareZ : 1.f - shareZ);
            auto cell = toUInt(cellZ) * toUInt(grid.x()) + toUInt(cellX);
            atomicAdd(photons,
                      cell * layerCount + layer,
                      toUInt(share * caught * causticPhotonUnits + 0.5f));
        }
    };

    auto below = [&](const Float& depth)
    { return bent * (depth + height.get()) - drift.xy() * depth; };
    auto above = [&](const Float& over)
    { return mirrored * (over - height.get()) - drift.zw() * over; };

    land(0u, below(layers.x()));
    land(1u, below(layers.y()));
    land(2u, above(layers.z()));
    land(3u, above(layers.w()));
}

void CausticResolveKernel::define()
{
    auto p = threadPosition();
    auto columns = gridWidth();
    auto rows = gridHeight();
    auto left = select(p.x > 0u, p.x - 1u, p.x);
    auto right = min(p.x + 1u, columns - 1u);
    auto back = select(p.y > 0u, p.y - 1u, p.y);
    auto front = min(p.y + 1u, rows - 1u);

    auto at = [&](const UInt& x, const UInt& z)
    {
        auto first = (z * columns + x) * layerCount;
        return float4(toFloat(photons[first]),
                      toFloat(photons[first + 1u]),
                      toFloat(photons[first + 2u]),
                      toFloat(photons[first + 3u]));
    };
    auto across = [&](const UInt& z)
    { return at(left, z) * 0.25f + at(p.x, z) * 0.5f + at(right, z) * 0.25f; };

    constexpr auto perCell =
        causticPhotonUnits
        * static_cast<float>(causticPhotonsPerSide * causticPhotonsPerSide);
    auto sum = across(back) * 0.25f + across(p.y) * 0.5f + across(front) * 0.25f;
    write(light, start + p.y * columns + p.x, sum * (1.f / perCell));
}
} // namespace EACPModels::Blocks
