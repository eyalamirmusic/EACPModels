#include "TemporalResolveProgram.h"

#include "../GBuffer/GBufferEncoding.h"
#include "../Program/CatmullRom.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
// The least weight the new frame has on the most responsive surface
// (withResponsiveness).
constexpr auto responsiveWeight = 0.3f;

Float3 toYCoCg(const Float3& rgb)
{
    auto y = rgb.x() * 0.25f + rgb.y() * 0.5f + rgb.z() * 0.25f;
    auto co = rgb.x() * 0.5f - rgb.z() * 0.5f;
    auto cg = rgb.y() * 0.5f - rgb.x() * 0.25f - rgb.z() * 0.25f;
    return float3(y, co, cg);
}

Float3 fromYCoCg(const Float3& colour)
{
    auto y = colour.x();
    auto co = colour.y();
    auto cg = colour.z();
    return float3(y + co - cg, y + cg, y - co - cg);
}

// Pulls the history towards the box's centre until it lies inside it, which
// keeps its hue where a clamp per channel would not.
Float3 clipToBox(const Float3& history, const Float3& low, const Float3& high)
{
    auto centre = (high + low) * 0.5f;
    auto extents = (high - low) * 0.5f + 1e-4f;
    auto offset = history - centre;
    auto units = abs(offset / extents);
    auto largest = max(units.x(), max(units.y(), units.z()));
    return select(largest > 1.f, centre + offset / largest, history);
}
} // namespace

TemporalResolveProgram::TemporalResolveProgram()
{
    auto exact = TextureSampling {TextureFilter::Nearest, TextureAddressMode::Clamp};
    currentImage.sampling = exact;
    motionImage.sampling = exact;
    historyImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void TemporalResolveProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = texelSize.xy();
    auto uv = fragmentCoordinate().xy() * texel;
    auto at = [&](const Texture2D& image, float x, float y)
    {
        auto offset = float2(texel.x() * x, texel.y() * y);
        return sampleLevel(image, uv + offset, 0.f);
    };

    auto current = at(currentImage, 0.f, 0.f).xyz();
    auto currentColour = toYCoCg(current);
    auto low = currentColour;
    auto high = currentColour;
    auto motionHere = at(motionImage, 0.f, 0.f);
    auto nearest = motionHere;
    auto inverseDepth = 1.f / max(motionHere.z(), 1e-4f);
    auto furthest = inverseDepth;
    auto closest = inverseDepth;
    auto isDithered = hasDitheredCoverage(motionHere);

    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            if (x == 0 && y == 0)
                continue;

            auto dx = static_cast<float>(x);
            auto dy = static_cast<float>(y);
            auto neighbour = toYCoCg(at(currentImage, dx, dy).xyz());
            low = min(low, neighbour);
            high = max(high, neighbour);

            auto motion = at(motionImage, dx, dy);
            nearest = select(motion.z() < nearest.z(), motion, nearest);

            auto neighbourInverse = 1.f / max(motion.z(), 1e-4f);
            furthest = min(furthest, neighbourInverse);
            closest = max(closest, neighbourInverse);
            isDithered = isDithered || hasDitheredCoverage(motion);
        }

    auto previousUv = uv - nearest.xy();
    auto history = toYCoCg(sampleCatmullRom(historyImage, previousUv, texelSize));
    auto clipped = clipToBox(history, low, high);

    auto responsiveness = clamp(motionHere.w() - 1.f, 0.f, 1.f);
    auto steadyWeight = select(isDithered, parameters.z(), parameters.x());
    auto weight =
        steadyWeight + max(responsiveWeight - steadyWeight, 0.f) * responsiveness;
    auto currentWeight = weight / (currentColour.x() + 1.f);
    auto historyWeight = (1.f - weight) / (max(clipped.x(), 0.f) + 1.f);
    auto blended = (currentColour * currentWeight + clipped * historyWeight)
                   / (currentWeight + historyWeight);

    auto onScreen = previousUv.x() >= 0.f && previousUv.x() <= 1.f
                    && previousUv.y() >= 0.f && previousUv.y() <= 1.f;
    auto readsHistory = parameters.y() > 0.5f && onScreen;
    auto resolved = select(readsHistory, fromYCoCg(blended), current);

    auto alpha = var(constant(1.f));
    auto resolveDepth = [&]
    {
        auto before = sampleLevel(historyImage, previousUv, 0.f).w();
        auto held = clamp(before, furthest, closest);
        auto keepsNearest = parameters.w() > 1.5f;
        auto followed = select(
            keepsNearest, max(held, inverseDepth), mix(held, inverseDepth, weight));
        alpha = select(readsHistory, followed, inverseDepth);
    };
    ifThen(parameters.w() > 0.5f, resolveDepth);

    setFragment(float4(max(resolved, 0.f), alpha.get()));
}
} // namespace EACPModels::Blocks
