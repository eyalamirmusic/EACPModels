#include "DeviceQuality.h"

#include "Analysis/ImageComparison.h"

#include <eacp/Core/Platform/Platform.h>

namespace EACPModels::Render
{
std::string_view qualityName(DeviceQuality quality)
{
    return quality == DeviceQuality::Full ? "full" : "reduced";
}

DeviceQuality qualityForThisDevice()
{
    if (eacp::Platform::isWeb() || eacp::Platform::isIOS()
        || eacp::Platform::isAndroid())
        return DeviceQuality::Reduced;

    if (drawsOnSoftwareRasteriser())
        return DeviceQuality::Reduced;

    return DeviceQuality::Full;
}

Blocks::RayTracingProfile rayTracingProfileFor(DeviceQuality quality)
{
    return quality == DeviceQuality::Full ? Blocks::RayTracingProfile::Full
                                          : Blocks::RayTracingProfile::Mobile;
}

Blocks::TracedLightingSettings tracedLightingFor(DeviceQuality quality)
{
    auto settings = Blocks::TracedLightingSettings {};
    settings.reflections = true;
    settings.shadows = true;
    settings.occlusion = true;
    settings.tier = Blocks::makeRayTracingTier(rayTracingProfileFor(quality));
    return Blocks::tracedSettingsWithinTier(settings);
}

RenderOptions personRenderOptions(DeviceQuality quality)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::AcesHill;
    options.multiscatterSpecular = true;
    options.shadows.enabled = true;
    options.shadows.spotMapSize = quality == DeviceQuality::Full ? 4096 : 1024;
    options.screenOcclusion.enabled = true;
    options.screenOcclusion.radius = 0.35f;
    // Area lights have no shadow maps and would shine under the shoes.
    options.screenOcclusion.contactOnDirectLight = 0.8f;
    options.temporalAntialiasing.enabled = true;
    return options;
}

Blocks::TraceGridSize reducedTraceGrid()
{
    return Blocks::tracedLightingGrid(reducedRenderWidth,
                                      reducedRenderHeight,
                                      tracedLightingFor(DeviceQuality::Reduced));
}

std::int64_t reducedTraceBytes()
{
    return Blocks::tracedLightingBytes(reducedTraceGrid(),
                                       tracedLightingFor(DeviceQuality::Reduced));
}

bool rayTracingIsAffordable(DeviceQuality quality, bool softwareRasteriser)
{
    if (quality == DeviceQuality::Full)
        return true;

    return !softwareRasteriser && reducedTraceGrid().pixels() > 0;
}

bool rayTracingIsAffordable(DeviceQuality quality)
{
    auto software = quality == DeviceQuality::Reduced && drawsOnSoftwareRasteriser();
    return rayTracingIsAffordable(quality, software);
}

bool heavySceneStartsRayTraced(DeviceQuality quality)
{
    return quality == DeviceQuality::Full;
}

double renderPixelBudgetFor(DeviceQuality quality)
{
    return quality == DeviceQuality::Full ? Blocks::defaultRenderPixelBudget
                                          : reducedRenderPixelBudget;
}

float renderScaleFor(DeviceQuality quality, int outputWidth, int outputHeight)
{
    return Blocks::getRenderScaleForPixelBudget(
        outputWidth, outputHeight, renderPixelBudgetFor(quality));
}

void enableRayTracedLighting(RenderOptions& options,
                             DeviceQuality quality,
                             float aoRadius,
                             bool globalIllumination)
{
    options.rayTracingTier =
        Blocks::makeRayTracingTier(rayTracingProfileFor(quality));
    options.rtAoRadius = aoRadius;
    setRayTracedLighting(options, true, globalIllumination);
}

void setRayTracedLighting(RenderOptions& options, bool on, bool globalIllumination)
{
    options.rtReflections = on;
    options.rtShadows = on;
    options.rtAo = on && options.rayTracingTier.occlusion;
    options.rtGlobalIllumination =
        on && globalIllumination && options.rayTracingTier.globalIllumination;
}
} // namespace EACPModels::Render
