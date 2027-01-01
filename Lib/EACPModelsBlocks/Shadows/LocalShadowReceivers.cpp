#include "LocalShadowReceivers.h"

#include <array>
#include <cmath>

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

// pointShadowDepth, the depth the map stores for a distance along the light's
// axis, falls by this much per unit of 1 / distance.
Float inverseDistanceFactor(const SpotSoftShadow& soft)
{
    return soft.farPlane * soft.nearPlane
           / max(soft.farPlane - soft.nearPlane, 1e-6f);
}

// How much the depth of the receiver's own plane changes across the map, per
// uv: a tap compared against it is not blocked by the surface it shades,
// however wide the filter. Limited to a plane tilted some 80 degrees.
Float2 receiverDepthSlope(const SpotShadowLookup& lookup,
                          const Float3& world,
                          const Float3& normal,
                          const SpotProjection& at,
                          const Float& depthFactor,
                          const Float& mapWorldWidth)
{
    constexpr auto steepest = 6.f;

    auto texelWorldSize = lookup.texelWorldSizePerDistance * at.distance;
    auto lifted = world + normal * (lookup.normalOffsetTexels * texelWorldSize);
    auto nearest = 1.f / max(lookup.clipOf(lifted).w(), 1e-6f);
    auto zero = normal.x() * 0.f;
    auto across = normalize(select(abs(normal.y()) < 0.8f,
                                   float3(-normal.z(), zero, normal.x()),
                                   float3(zero, normal.z(), -normal.y())));
    auto along = cross(normal, across);

    auto changeAlong = [&](const Float3& tangent)
    {
        auto clip = lookup.clipOf(lifted + tangent * (at.distance * 0.01f));
        auto inverse = 1.f / max(clip.w(), 1e-6f);
        auto uv = float2(clip.x() * inverse * 0.5f + 0.5f,
                         0.5f - clip.y() * inverse * 0.5f);
        return float3(uv - at.uv, (nearest - inverse) * depthFactor);
    };

    auto a = changeAlong(across);
    auto b = changeAlong(along);
    auto area = a.x() * b.y() - a.y() * b.x();
    auto safeArea = select(abs(area) > 1e-12f, area, 1e-12f);
    auto slope = float2(a.z() * b.y() - b.z() * a.y(), b.z() * a.x() - a.z() * b.x())
                 / safeArea;
    auto limit =
        steepest * mapWorldWidth * depthFactor / (at.distance * at.distance);
    return slope * min(limit / max(length(slope), 1e-12f), 1.f);
}

// Where the blocker search looks, inside the unit disc.
using SearchTap = std::array<float, 2>;

constexpr auto searchTaps = std::to_array<SearchTap>({
    {0.f, 0.f},
    {0.35f, 0.2f},
    {-0.35f, 0.2f},
    {0.f, -0.4f},
    {0.f, 0.94f},
    {0.89f, 0.29f},
    {0.55f, -0.76f},
    {-0.55f, -0.76f},
    {-0.89f, 0.29f},
});

// The closest to the receiver a blocker is told apart, as a share of the way
// to the near plane. The planes halve the ratio of what is left each time, so
// five of them place a blocker within 8% of its gap, near or far.
constexpr auto closestSearchedShare = 1.f / 128.f;

// How much further out than the emitter reaches a blocker still counts, so
// that the edge of a penumbra is found.
constexpr auto searchConeMargin = 1.25f;

// Taps16 lies in a square rather than a disc: this much of a radius spreads
// it as a disc of the whole radius is.
constexpr auto filterSpread = 0.85f;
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
    auto mapWorldWidth =
        max(at.distance * lookup.texelWorldSizePerDistance * mapSize, 1e-6f);
    auto largest = texelUv * maxSoftShadowTexels;
    auto depthFactor = inverseDistanceFactor(soft);

    auto deepest = max(at.distance - max(soft.nearPlane, 1e-4f), 1e-4f);
    auto radiusOf = [&](const Float& gap)
    {
        return soft.lightSize * 0.5f * gap / max(at.distance - gap, 1e-4f)
               / mapWorldWidth;
    };
    auto searchRadius = clamp(radiusOf(deepest), texelUv, largest);

    auto lit = program.var(1.f);

    auto shadeWhereInFront = [&]
    {
        auto slope = receiverDepthSlope(
            lookup, world, normal, at, depthFactor, mapWorldWidth);

        // How far in front of the receiver a blocker at a tap has to be for
        // the emitter to reach around it that far out.
        auto closestGapOf = [&](const SearchTap& tap)
        {
            auto out = std::hypot(tap[0], tap[1]) / searchConeMargin;
            auto reach = searchRadius * (2.f * out) * mapWorldWidth
                         / max(soft.lightSize, 1e-6f);
            return min(at.distance * reach / (reach + 1.f), deepest);
        };

        auto blockedAt = [&](const SearchTap& tap, const Float& gap)
        {
            auto offset = float2(searchRadius * tap[0], searchRadius * tap[1]);
            auto lift = depthFactor * gap / (at.distance * (at.distance - gap));
            auto taps = gatherCompare(lookup.maps,
                                      at.uv + offset,
                                      lookup.layer,
                                      at.reference + dot(slope, offset) - lift);
            return 1.f
                   - dot(taps, float4(program.constant(0.25f), 0.25f, 0.25f, 0.25f));
        };

        auto blocked = Vector<Float> {};
        auto blockedShare = program.constant(0.f);

        for (const auto& tap: searchTaps)
        {
            blocked.add(blockedAt(tap, closestGapOf(tap)));
            blockedShare = blockedShare + blocked.back();
        }

        auto radius = program.var(lookup.filterRadius);

        auto widenToPenumbra = [&]
        {
            // Each blocker counts by 1 / its gap, as the further ones are
            // found over more of the search.
            auto inverseGaps = program.constant(0.f);

            auto total = program.constant(0.f);

            for (int index = 0; index < blocked.size(); ++index)
            {
                const auto& tap = searchTaps[static_cast<std::size_t>(index)];
                auto closest = closestGapOf(tap);
                auto under = max(closest, deepest * closestSearchedShare);
                auto over = deepest;

                for (int plane = 1; plane < softShadowSearchPlanes; ++plane)
                {
                    auto middle = sqrt(under * over);
                    auto isFurther = blockedAt(tap, middle) > blocked[index] * 0.5f;
                    under = select(isFurther, middle, under);
                    over = select(isFurther, over, middle);
                }

                auto gap = sqrt(under * over);
                auto insideCone =
                    clamp(gap / max(closest, 1e-5f) * 2.f - 2.f, 0.f, 1.f);
                auto weight = blocked[index] * insideCone;
                total = total + weight;
                inverseGaps = inverseGaps + weight / gap;
            }

            auto gap = min(total / max(inverseGaps, 1e-6f), deepest);
            radius = clamp(radiusOf(gap) * filterSpread,
                           lookup.filterRadius,
                           max(largest, lookup.filterRadius));
        };

        program.ifThen(blockedShare > 1e-3f, widenToPenumbra);

        auto compareAt = [&](const Float2& uv)
        {
            return sampleCompareLevel(lookup.maps,
                                      uv,
                                      lookup.layer,
                                      at.reference + dot(slope, uv - at.uv));
        };

        lit = averageShadowComparisons(
            program, ShadowFilter::Taps16, at.uv, radius.get(), compareAt);
    };

    program.ifThen(at.inFront, shadeWhereInFront);
    return lit.get();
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
