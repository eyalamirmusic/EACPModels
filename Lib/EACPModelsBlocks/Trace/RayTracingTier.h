#pragma once

#include "TraceTypes.h"

#include <functional>

// How much tracing a device is given: the resolution rays are traced at, how
// many go out per pixel, how far reflections reach down the roughness range
// and how hard the denoiser works. A game takes the tier chosen for its
// platform (chooseRayTracingTier) or picks a profile itself.
namespace EACPModels::Blocks
{
struct RayTracingTier
{
    // The trace grid's size per axis, as a share of the image's: 0.5 traces a
    // quarter of the pixels.
    float resolutionScale = 1.f;

    // The grid ambient occlusion and global illumination are traced and
    // denoised at, per axis, as a share of the trace grid: both change slowly
    // across a surface, so below 1 they are upsampled onto each trace pixel's
    // own surface (TraceUpsampleKernel).
    float softLightingScale = 1.f;

    // The grid reflections off see-through surfaces are traced at
    // (TracedLighting::renderOverlay), as a share of the trace grid too.
    float overlayScale = 1.f;

    // Surfaces a reflection ray bounces off; reflections are traced one
    // bounce deep, so only 1 is drawn.
    int bounces = 1;

    int reflectionRaysPerPixel = 1;
    int shadowRaysPerPixel = 1;
    int occlusionRaysPerPixel = 2;
    // Each with one shadow ray more, from what it hits toward a light.
    int globalIlluminationRaysPerPixel = 1;

    // The rays occlusion and shadows gather per pixel (and per light) in the
    // one frame their history starts from nothing, as after a cut, which a
    // ray or two alone leaves mottled. Traced as repeats of that frame's own,
    // so they take time but no memory. 0 traces that frame as any other.
    int visibilityRaysAfterCut = 0;

    // Surfaces rougher than this reflect only the environment.
    float reflectionRoughnessCutoff = 0.6f;

    // The denoiser's a-trous passes.
    int denoiserIterations = 3;

    // Drops a pass for each halving of softLightingScale and overlayScale on
    // the grids they shrink: each pass doubles the filter's reach, so the
    // coarser grid blurs about as much of the picture for less.
    bool fewerPassesOnCoarserGrids = false;

    // Whether ambient occlusion is traced at all: off, a request for it is
    // ignored and its buffers are not made.
    bool occlusion = true;

    // The same for global illumination.
    bool globalIllumination = true;

    // The most the traced lighting's grid-sized buffers may take together
    // (tracedLightingBytes): the grid shrinks to fit, and tracing stops where
    // even minimumBudgetedTracePixels would not. 0 leaves it unbounded.
    std::int64_t memoryBudgetBytes = 0;

    bool operator==(const RayTracingTier&) const = default;
};

enum class RayTracingProfile
{
    // Every pixel traced, as desktops and hardware ray queries afford.
    Full,
    // Full's rays on coarser grids, for heavy scenes: three quarters of the
    // image per axis for reflections and shadows, and half for occlusion,
    // global illumination and what glass reflects.
    Balanced,
    // The web's: a quarter of the pixels, one ray of each kind, a narrower
    // roughness range and a lighter denoiser.
    Reduced,
    // A phone's: Reduced without ambient occlusion or global illumination, its
    // grid shrunk to fit mobileTraceMemoryBudget.
    Mobile
};

// What the Mobile profile's traced lighting may allocate, a small share of a
// phone's memory.
inline constexpr std::int64_t mobileTraceMemoryBudget = std::int64_t {96} << 20;

// The fewest trace pixels a budgeted tier traces with, about 160 x 90: below
// them the lighting is too coarse to be worth its cost.
inline constexpr int minimumBudgetedTracePixels = 160 * 90;

RayTracingTier makeRayTracingTier(RayTracingProfile profile);

// Reduced on the web, Full elsewhere.
RayTracingProfile chooseRayTracingProfile(bool onTheWeb);

// Whether this build runs in a browser.
bool isWebPlatform();

// The tier for this platform: makeRayTracingTier(chooseRayTracingProfile(
// isWebPlatform())).
RayTracingTier chooseRayTracingTier();

// The trace grid for a width x height image: each side scaled, at least 1.
struct TraceGridSize
{
    int width = 0;
    int height = 0;

    int pixels() const { return width * height; }
    bool operator==(const TraceGridSize&) const = default;
};

TraceGridSize traceGridSize(int width, int height, const RayTracingTier& tier);

// The tier's grids within a trace grid: occlusion's and global
// illumination's, and see-through surfaces'.
TraceGridSize softLightingGrid(const TraceGridSize& grid,
                               const RayTracingTier& tier);
TraceGridSize overlayGrid(const TraceGridSize& grid, const RayTracingTier& tier);

// The most one storage binding may hold on every backend: WebGPU's default
// maxStorageBufferBindingSize and the least maxStorageBufferRange Vulkan
// allows.
inline constexpr std::int64_t maxTraceBindingBytes = std::int64_t {128} << 20;

// The largest buffer the traced lighting binds, per trace pixel, for a tier:
// the rays, the shadow rays one lane per traced light.
std::int64_t largestTraceBytesPerPixel(const RayTracingTier& tier);

// The grid, shrunk evenly on both sides where needed, so that the largest
// buffer stays within maxBytes.
TraceGridSize fitTraceGrid(const TraceGridSize& grid,
                           const RayTracingTier& tier,
                           std::int64_t maxBytes = maxTraceBindingBytes);

// The grid, shrunk evenly on both sides where needed, so that bytesOf(grid)
// stays within maxBytes; 1 x 1 at the least.
TraceGridSize
    shrinkTraceGrid(const TraceGridSize& grid,
                    const std::function<std::int64_t(const TraceGridSize&)>& bytesOf,
                    std::int64_t maxBytes);
} // namespace EACPModels::Blocks
