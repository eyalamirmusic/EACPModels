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
                                          : Blocks::RayTracingProfile::Reduced;
}

bool rayTracingIsAffordable(DeviceQuality quality)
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
                             float aoRadius)
{
    setRayTracedLighting(options, true);
    options.rtAoRadius = aoRadius;
    options.rayTracingTier =
        Blocks::makeRayTracingTier(rayTracingProfileFor(quality));
}

void setRayTracedLighting(RenderOptions& options, bool on)
{
    options.rtReflections = on;
    options.rtShadows = on;
    options.rtAo = on;
}
} // namespace EACPModels::Render
