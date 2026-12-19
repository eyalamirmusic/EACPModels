#include "RayTracingTier.h"
#include "TraceLights.h"
#include "TraceResolve.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
RayTracingTier makeRayTracingTier(RayTracingProfile profile)
{
    auto tier = RayTracingTier {};

    if (profile == RayTracingProfile::Reduced)
    {
        tier.resolutionScale = 0.5f;
        tier.occlusionRaysPerPixel = 1;
        tier.reflectionRoughnessCutoff = 0.4f;
        tier.denoiserIterations = 2;
    }

    return tier;
}

RayTracingProfile chooseRayTracingProfile(bool onTheWeb)
{
    return onTheWeb ? RayTracingProfile::Reduced : RayTracingProfile::Full;
}

bool isWebPlatform()
{
#ifdef __EMSCRIPTEN__
    return true;
#else
    return false;
#endif
}

RayTracingTier chooseRayTracingTier()
{
    return makeRayTracingTier(chooseRayTracingProfile(isWebPlatform()));
}

TraceGridSize traceGridSize(int width, int height, const RayTracingTier& tier)
{
    auto scale = std::clamp(tier.resolutionScale, 0.05f, 1.f);
    auto scaled = [&](int extent)
    {
        if (extent <= 0)
            return 0;

        auto size =
            static_cast<int>(std::lround(static_cast<float>(extent) * scale));
        return std::max(size, 1);
    };

    return {scaled(width), scaled(height)};
}

std::int64_t largestTraceBytesPerPixel(const RayTracingTier& tier)
{
    auto atLeastOne = [](int value)
    { return static_cast<std::int64_t>(std::max(value, 1)); };
    auto rays =
        std::max({atLeastOne(tier.reflectionRaysPerPixel),
                  maxTracedShadowLights * atLeastOne(tier.shadowRaysPerPixel),
                  atLeastOne(tier.occlusionRaysPerPixel)});
    auto rayBytes = rays * static_cast<std::int64_t>(sizeof(TraceRay));
    auto recordBytes =
        tracedLightingRecordCount * static_cast<std::int64_t>(sizeof(Vec4));
    return std::max(rayBytes, recordBytes);
}

TraceGridSize fitTraceGrid(const TraceGridSize& grid,
                           const RayTracingTier& tier,
                           std::int64_t maxBytes)
{
    auto perPixel = largestTraceBytesPerPixel(tier);
    auto pixels = static_cast<std::int64_t>(grid.pixels());

    if (pixels <= 0 || pixels * perPixel <= maxBytes)
        return grid;

    auto fitted = grid;
    auto shrink = std::sqrt(static_cast<double>(maxBytes)
                            / static_cast<double>(pixels * perPixel));

    while (true)
    {
        fitted.width =
            std::max(static_cast<int>(static_cast<double>(grid.width) * shrink), 1);
        fitted.height =
            std::max(static_cast<int>(static_cast<double>(grid.height) * shrink), 1);

        if (static_cast<std::int64_t>(fitted.pixels()) * perPixel <= maxBytes
            || (fitted.width == 1 && fitted.height == 1))
            return fitted;

        shrink *= 0.99;
    }
}
} // namespace EACPModels::Blocks
