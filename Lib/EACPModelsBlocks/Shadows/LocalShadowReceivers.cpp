#include "LocalShadowReceivers.h"

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

Float largestAxisOf(const Float3& direction)
{
    return max(abs(direction.x()), max(abs(direction.y()), abs(direction.z())));
}

// Where a receiver lands in a spot light's map, lifted along its normal.
struct SpotProjection
{
    Float distance;
    Float2 uv;
    Float reference;
    Bool inFront;
};

SpotProjection projectIntoSpot(const SpotShadowLookup& lookup,
                               const Float3& world,
                               const Float3& normal)
{
    auto distance = max(dot(world - lookup.lightPosition, lookup.lightAxis), 1e-3f);
    auto texelWorldSize = lookup.texelWorldSizePerDistance * distance;
    auto lifted = world + normal * (lookup.normalOffsetTexels * texelWorldSize);
    auto clip = lookup.clipOf(lifted);
    auto w = max(clip.w(), 1e-6f);
    auto projected = clip.xyz() / w;
    auto uv = float2(projected.x() * 0.5f + 0.5f, 0.5f - projected.y() * 0.5f);
    return {distance, uv, min(projected.z(), 1.f), clip.w() > 0.f};
}

// pointShadowDepth, the depth the map stores for a distance along the
// light's axis, in the shader.
Float depthOf(const Float& distance, const SpotSoftShadow& soft)
{
    auto range = max(soft.farPlane - soft.nearPlane, 1e-6f);
    return soft.farPlane * (distance - soft.nearPlane)
           / (range * max(distance, 1e-6f));
}
} // namespace

GPU::Float sampleSpotShadow(ComposedProgram& program,
                            const SpotShadowLookup& lookup,
                            const ShadowFilterChoice& filter,
                            const GPU::Float3& world,
                            const GPU::Float3& normal)
{
    using namespace eacp::GPU;

    if (filter.isFixedOff())
        return program.constant(1.f);

    auto at = projectIntoSpot(lookup, world, normal);

    auto compareAt = [&](const Float2& uv)
    { return sampleCompareLevel(lookup.maps, uv, lookup.layer, at.reference); };

    auto lit = filter.average(program, at.uv, lookup.filterRadius, compareAt);
    return select(at.inFront, lit, program.constant(1.f));
}

GPU::Float sampleSoftSpotShadow(ComposedProgram& program,
                                const SpotShadowLookup& lookup,
                                const SpotSoftShadow& soft,
                                const GPU::Float3& world,
                                const GPU::Float3& normal)
{
    using namespace eacp::GPU;

    auto at = projectIntoSpot(lookup, world, normal);
    auto mapSize = toFloat(dimensions(lookup.maps).x());
    auto texelUv = 1.f / max(mapSize, 1.f);
    auto mapWorldWidth = at.distance * lookup.texelWorldSizePerDistance * mapSize;
    auto largest = texelUv * maxSoftShadowTexels;

    // The emitter seen from the receiver, where it crosses the near plane:
    // as far out as a blocker can be and still shadow it.
    auto nearest = max(soft.nearPlane, 1e-4f);
    auto reach = soft.lightSize * (at.distance - nearest) / at.distance
                 * (at.distance / nearest) / max(mapWorldWidth, 1e-6f);
    auto searchRadius = clamp(reach, texelUv, largest);

    // A comparing depth map has no plain read on every backend (GLSL's
    // shadow samplers), so the blockers' depths are found by comparison:
    // the share of the search's texels in front of each of a few planes
    // spaced evenly between the near plane and the receiver is their
    // distribution, whose mean is the blocker distance.
    auto blockedShareAt = [&](const Float& reference)
    {
        auto lit = program.constant(0.f);

        for (int corner = 0; corner < 4; ++corner)
        {
            auto offset = float2(program.constant(corner % 2 == 0 ? -0.5f : 0.5f),
                                 corner < 2 ? -0.5f : 0.5f);
            auto taps = gatherCompare(
                lookup.maps, at.uv + offset * searchRadius, lookup.layer, reference);
            lit = lit
                  + dot(taps, float4(program.constant(0.25f), 0.25f, 0.25f, 0.25f));
        }

        return 1.f - lit * 0.25f;
    };

    auto step = max(at.distance - nearest, 0.f) / softShadowSearchPlanes;
    auto previousDistance = nearest;
    auto previousShare = program.constant(0.f);
    auto weightedDistance = program.constant(0.f);
    auto blockedShare = program.constant(0.f);

    for (int plane = 1; plane <= softShadowSearchPlanes; ++plane)
    {
        auto planeDistance = nearest + step * static_cast<float>(plane);
        auto reference = plane == softShadowSearchPlanes
                             ? at.reference
                             : depthOf(planeDistance, soft);
        auto share = max(blockedShareAt(reference), previousShare);
        weightedDistance =
            weightedDistance
            + (share - previousShare) * (previousDistance + planeDistance) * 0.5f;
        previousShare = share;
        previousDistance = planeDistance;
        blockedShare = share;
    }

    auto blockerCount = blockedShare;
    auto blockerDistance = max(weightedDistance / max(blockedShare, 1e-4f), 1e-4f);
    auto penumbra = max(at.distance - blockerDistance, 0.f) * soft.lightSize
                    / blockerDistance / max(mapWorldWidth, 1e-6f);
    auto radius =
        clamp(penumbra, lookup.filterRadius, max(largest, lookup.filterRadius));

    auto compareAt = [&](const Float2& uv)
    { return sampleCompareLevel(lookup.maps, uv, lookup.layer, at.reference); };

    auto lit = averageShadowComparisons(
        program, ShadowFilter::Taps16, at.uv, radius, compareAt);
    auto blocked = blockerCount > 1e-3f;
    return select(at.inFront && blocked, lit, program.constant(1.f));
}

GPU::Float samplePointShadow(ComposedProgram& program,
                             const PointShadowLookup& lookup,
                             const GPU::Float3& world,
                             const GPU::Float3& normal)
{
    using namespace eacp::GPU;

    auto unbiased = largestAxisOf(world - lookup.lightPosition);
    auto texelWorldSize = lookup.texelWorldSizePerDistance * unbiased;
    auto toReceiver = world + normal * (lookup.normalOffsetTexels * texelWorldSize)
                      - lookup.lightPosition;
    auto major = max(largestAxisOf(toReceiver), 1e-4f);
    auto reference = lookup.farPlane * (major - lookup.nearPlane)
                     / ((lookup.farPlane - lookup.nearPlane) * major);
    auto spread =
        lookup.texelWorldSizePerDistance * lookup.filterSpacingTexels * major;

    auto tap = [&](float x, float y, float z)
    {
        auto offset = float3(program.constant(x), y, z) * spread;
        return sampleCompareLevel(
            lookup.map, toReceiver + offset, min(reference, 1.f));
    };

    return (tap(1.f, 1.f, 1.f) + tap(-1.f, -1.f, 1.f) + tap(1.f, -1.f, -1.f)
            + tap(-1.f, 1.f, -1.f))
           * 0.25f;
}
} // namespace EACPModels::Blocks
