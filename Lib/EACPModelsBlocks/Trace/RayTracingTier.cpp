#include "RayTracingTier.h"
#include "TraceLights.h"
#include "TraceResolve.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
TraceGridSize scaledGrid(const TraceGridSize& grid, float requestedScale)
{
    auto scale = std::clamp(requestedScale, 0.05f, 1.f);
    auto scaled = [&](int extent)
    {
        if (extent <= 0)
            return 0;

        auto size =
            static_cast<int>(std::lround(static_cast<float>(extent) * scale));
        return std::max(size, 1);
    };

    return {scaled(grid.width), scaled(grid.height)};
}
} // namespace

RayTracingTier makeRayTracingTier(RayTracingProfile profile)
{
    auto tier = RayTracingTier {};

    if (profile == RayTracingProfile::Full)
        return tier;

    if (profile == RayTracingProfile::Balanced)
    {
        constexpr auto halfTheImage = 2.f / 3.f;
        tier.resolutionScale = 0.75f;
        tier.softLightingScale = halfTheImage;
        tier.overlayScale = halfTheImage;
        return tier;
    }

    tier.resolutionScale = 0.5f;
    tier.occlusionRaysPerPixel = 1;
    tier.reflectionRoughnessCutoff = 0.4f;
    tier.denoiserIterations = 2;

    if (profile == RayTracingProfile::Mobile)
    {
        tier.occlusion = false;
        tier.globalIllumination = false;
        tier.memoryBudgetBytes = mobileTraceMemoryBudget;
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
    return scaledGrid({width, height}, tier.resolutionScale);
}

TraceGridSize softLightingGrid(const TraceGridSize& grid, const RayTracingTier& tier)
{
    return scaledGrid(grid, tier.softLightingScale);
}

TraceGridSize overlayGrid(const TraceGridSize& grid, const RayTracingTier& tier)
{
    return scaledGrid(grid, tier.overlayScale);
}

std::int64_t largestTraceBytesPerPixel(const RayTracingTier& tier)
{
    auto atLeastOne = [](int value)
    { return static_cast<std::int64_t>(std::max(value, 1)); };
    auto rays =
        std::max({atLeastOne(tier.reflectionRaysPerPixel),
                  maxTracedShadowLights * atLeastOne(tier.shadowRaysPerPixel),
                  atLeastOne(tier.occlusionRaysPerPixel),
                  atLeastOne(tier.globalIlluminationRaysPerPixel)});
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
    auto bytesOf = [perPixel](const TraceGridSize& size)
    { return static_cast<std::int64_t>(size.pixels()) * perPixel; };
    return shrinkTraceGrid(grid, bytesOf, maxBytes);
}

TraceGridSize
    shrinkTraceGrid(const TraceGridSize& grid,
                    const std::function<std::int64_t(const TraceGridSize&)>& bytesOf,
                    std::int64_t maxBytes)
{
    auto bytes = bytesOf(grid);

    if (grid.pixels() <= 0 || bytes <= maxBytes)
        return grid;

    auto fitted = grid;
    auto shrink = std::sqrt(static_cast<double>(std::max<std::int64_t>(maxBytes, 0))
                            / static_cast<double>(bytes));

    while (true)
    {
        fitted.width =
            std::max(static_cast<int>(static_cast<double>(grid.width) * shrink), 1);
        fitted.height =
            std::max(static_cast<int>(static_cast<double>(grid.height) * shrink), 1);

        if (bytesOf(fitted) <= maxBytes || (fitted.width == 1 && fitted.height == 1))
            return fitted;

        shrink *= 0.99;
    }
}
} // namespace EACPModels::Blocks
