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

// False on a software rasteriser, where even the reduced tier's traced
// lighting multiplies a frame's cost: a demo that is not about ray tracing
// starts with it off there.
bool rayTracingIsAffordable();

// Turns on ray-traced reflections, shadows and ambient occlusion reaching
// aoRadius world units, at the quality's ray tracing tier.
void enableRayTracedLighting(RenderOptions& options,
                             DeviceQuality quality,
                             float aoRadius);

// Switches the ray-traced reflections, shadows and occlusion together,
// keeping the tier and radius.
void setRayTracedLighting(RenderOptions& options, bool on);
} // namespace EACPModels::Render
