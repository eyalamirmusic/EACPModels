#pragma once

#include "../GBuffer/GBufferTargets.h"
#include "../Trace/RayTracingTier.h"
#include "ScreenOcclusionKernels.h"
#include "ScreenOcclusionSampling.h"

#include <optional>

// Ambient occlusion from the G-buffer alone, at half its size: what is on the
// screen darkens what is near it, animated characters included, with no ray
// tracing. With no pass open, after the G-buffer and before the scene:
//
//   if (occlusion.render(frame, gBuffer, camera, settings))
//       // the scene's shader reads occlusion.result() with
//       // sampleScreenOcclusion, and scales its light by it
//
// Its noise is still from frame to frame.
namespace EACPModels::Blocks
{
struct ScreenOcclusionSettings
{
    bool enabled = false;

    // How far a surface reaches to darken another, in metres.
    float radius = 0.6f;

    // How much of the light it may take; 0 takes none.
    float intensity = 1.f;

    // The reach, in metres, of a second and tighter darkening where surfaces
    // touch, as a foot does the ground, and how much light that may take.
    float contactDistance = 0.12f;
    float contactIntensity = 1.f;

    // How much direct light the contact takes too: for scenes lit by lights
    // without shadow maps, whose light would reach under a foot. 0 leaves
    // direct light alone.
    float contactOnDirectLight = 0.f;
};

class ScreenOcclusion final
{
public:
    ScreenOcclusion();
    ~ScreenOcclusion();
    ScreenOcclusion(ScreenOcclusion&&) noexcept;
    ScreenOcclusion& operator=(ScreenOcclusion&&) noexcept;

    // The camera is the one the G-buffer was drawn with
    // (TraceCamera::fromView). False, with no result, while disabled or
    // without a G-buffer, or when a buffer or program could not be made.
    bool render(GPU::Frame& frame,
                const GBufferTargets& gBuffer,
                const TraceCamera& camera,
                const ScreenOcclusionSettings& settings);

    bool render(GPU::Frame& frame,
                const GPU::Texture& surfaceImage,
                const GPU::Texture& motionImage,
                const TraceCamera& camera,
                const ScreenOcclusionSettings& settings);

    // The last render's records, one float4 per pixel of the grid
    // (ScreenOcclusionComposeKernel); null without a result.
    const GPU::Buffer* result() const;
    TraceGridSize gridSize() const;

private:
    struct Kernels;

    bool prepare(int width, int height);

    OwningPointer<Kernels> kernels;
    std::optional<GPU::Buffer> surfaces;
    std::optional<GPU::Buffer> occlusion;
    std::optional<GPU::Buffer> blurred;
    std::optional<GPU::Buffer> records;
    TraceGridSize grid;
    bool hasResult = false;
};
} // namespace EACPModels::Blocks
