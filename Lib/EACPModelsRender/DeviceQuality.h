#pragma once

#include "Renderer.h"

#include <EACPModelsBlocks/Trace/TracedLighting.h>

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

// About 1280 x 720: what a Reduced frame draws before temporal upscaling
// fills the screen, where a phone's drawable can hold ten times as many.
inline constexpr auto reducedRenderWidth = 1280;
inline constexpr auto reducedRenderHeight = 720;
inline constexpr auto reducedRenderPixelBudget =
    static_cast<double>(reducedRenderWidth) * reducedRenderHeight;

// The traced lighting a demo asks for at this quality, everything the tier
// allows on: at Reduced, the blocks' Mobile profile (no ambient occlusion, the
// grid held to Blocks::mobileTraceMemoryBudget).
Blocks::TracedLightingSettings tracedLightingFor(DeviceQuality quality);

// For a view that shows a person: skin that light spreads under, soft hair, hair
// colours that stay true, contact shadows, and no shader that D3D12 compiles at
// first use. Needs a view of one sample. The exposure and the light of the
// environment are the scene's to choose.
RenderOptions personRenderOptions(DeviceQuality quality = qualityForThisDevice());

// The trace grid and its tracedLightingBytes for a Reduced frame of
// reducedRenderWidth x reducedRenderHeight; empty where the budget cannot
// hold a sensible grid.
Blocks::TraceGridSize reducedTraceGrid();
std::int64_t reducedTraceBytes();

// Full quality always affords ray tracing. Reduced (the web, phones) affords
// it on eacp's compute fallback at the Mobile profile, when its memory budget
// holds a grid for a Reduced frame, but never on a software rasteriser, whose
// time it cannot spare.
bool rayTracingIsAffordable(DeviceQuality quality, bool softwareRasteriser);

// The same for this device. A budgeted tier prints its grid and memory when
// it first traces (Blocks::TracedLighting::render).
bool rayTracingIsAffordable(DeviceQuality quality = qualityForThisDevice());

// Whether a scene that ray tracing makes about twice as slow starts with it:
// at Full only, where a Reduced frame is better spent on its frame rate.
bool heavySceneStartsRayTraced(DeviceQuality quality);

// The pixels a frame draws at this quality before upscaling: about
// Blocks::defaultRenderPixelBudget at Full, reducedRenderPixelBudget at
// Reduced.
double renderPixelBudgetFor(DeviceQuality quality);

// The RenderOptions::renderScale that draws an outputWidth x outputHeight
// frame within the quality's pixel budget: 1 when it fits.
float renderScaleFor(DeviceQuality quality, int outputWidth, int outputHeight);

// Turns on ray-traced reflections, shadows and ambient occlusion reaching
// aoRadius world units, at the quality's ray tracing tier, and one-bounce
// global illumination too where asked for and the tier traces it.
void enableRayTracedLighting(RenderOptions& options,
                             DeviceQuality quality,
                             float aoRadius,
                             bool globalIllumination = false);

// Switches the ray-traced reflections, shadows and occlusion together,
// keeping the tier and radius; global illumination joins them only where
// asked for and the tier traces it, and is off otherwise.
void setRayTracedLighting(RenderOptions& options,
                          bool on,
                          bool globalIllumination = false);
} // namespace EACPModels::Render
