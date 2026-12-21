#pragma once

#include "Renderer.h"

#include <string_view>

namespace EACPModels::Render
{
// How much a demo asks of the device. Full is the desktop's; Reduced is the
// web's, a phone's and a software rasterizer's: the same scene with lighter
// effects, and ray tracing at the blocks' reduced profile.
enum class DeviceQuality
{
    Full,
    Reduced
};

std::string_view qualityName(DeviceQuality quality);

// The quality for this platform and GPU::Device::shared().
DeviceQuality qualityForThisDevice();

Blocks::RayTracingProfile rayTracingProfileFor(DeviceQuality quality);

// True only at Full quality. Reduced is the web's, a phone's and a software
// rasteriser's: there traced lighting runs on eacp's compute fallback, whose
// per-pixel buffers and passes a phone's memory and a software rasteriser's
// time cannot spare, so a demo starts with it off there.
bool rayTracingIsAffordable(DeviceQuality quality = qualityForThisDevice());

// About 1280 x 720: what a Reduced frame draws before temporal upscaling
// fills the screen, where a phone's drawable can hold ten times as many.
inline constexpr auto reducedRenderPixelBudget = 1280.0 * 720.0;

// The pixels a frame draws at this quality before upscaling: about
// Blocks::defaultRenderPixelBudget at Full, reducedRenderPixelBudget at
// Reduced.
double renderPixelBudgetFor(DeviceQuality quality);

// The RenderOptions::renderScale that draws an outputWidth x outputHeight
// frame within the quality's pixel budget: 1 when it fits.
float renderScaleFor(DeviceQuality quality, int outputWidth, int outputHeight);

// Turns on ray-traced reflections, shadows and ambient occlusion reaching
// aoRadius world units, at the quality's ray tracing tier.
void enableRayTracedLighting(RenderOptions& options,
                             DeviceQuality quality,
                             float aoRadius);

// Switches the ray-traced reflections, shadows and occlusion together,
// keeping the tier and radius.
void setRayTracedLighting(RenderOptions& options, bool on);
} // namespace EACPModels::Render
