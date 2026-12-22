#pragma once

#include "TraceTypes.h"

// What a pixel's traced samples come to, as the float4 signal TraceDenoiser
// filters, and the record a renderer's shader reads once they are denoised.
// Each is dispatched over the trace grid.
namespace EACPModels::Blocks
{
// The visible fraction of a pixel's any-hit samples, per lane: one lane (an
// occlusion signal, written to xyz) or three (shadows, one light per
// channel). w is 1. A pixel with nothing in it reads 1.
struct VisibilityResolveKernel final : GPU::ComputeProgram
{
    VisibilityResolveKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> visibility;
    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::OutputBuffer> signal;
    GPU::Uniform<GPU::UInt> samples;
    GPU::Uniform<GPU::UInt> lanes;
    // 1 for the channels past the lanes to read 1, as shadow channels no light
    // has do, instead of repeating the lanes there are.
    GPU::Uniform<GPU::UInt> restIsLit;

    EACP_SHADER(visibility, surfaces, signal, samples, lanes, restIsLit)
};

// The mean radiance of a pixel's active rays (ReflectionShadingKernel's
// records), w 1; all zero where none was active.
struct RadianceResolveKernel final : GPU::ComputeProgram
{
    RadianceResolveKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> radiance;
    GPU::Uniform<GPU::OutputBuffer> signal;
    GPU::Uniform<GPU::UInt> samples;

    EACP_SHADER(radiance, signal, samples)
};

// A signal traced on a coarser grid, blended onto each pixel of a finer one
// from the four coarse pixels around it, weighted toward those lying in the
// pixel's own plane and facing its way. Both grids' surfaces are records as
// TraceSurfaces.h lays them out. A pixel with no surface near it on the coarse
// grid reads nothingNear. Dispatched over the finer grid.
struct TraceUpsampleKernel final : GPU::ComputeProgram
{
    TraceUpsampleKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> coarseSignal;
    GPU::Uniform<GPU::InputBuffer> coarseSurfaces;
    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::OutputBuffer> signal;
    // xy: the coarse grid's size in pixels.
    GPU::Uniform<GPU::Float4> coarseSize;
    GPU::Uniform<GPU::Float4> nothingNear;

    EACP_SHADER(
        coarseSignal, coarseSurfaces, surfaces, signal, coarseSize, nothingNear)
};

// The traced lighting a renderer's shader reads, three float4 records per
// trace pixel:
//   (reflected radiance, its weight)   the weight 0 where no reflection was
//                                      traced, fading to 0 toward the
//                                      roughness cutoff
//   (visibility of lights 0-2, occlusion)
//   (view depth, bounced light)        the depth -1 where nothing was drawn,
//                                      for an upsample that keeps to its
//                                      surface; the light is the irradiance
//                                      over pi, so that times a diffuse
//                                      colour it is the radiance reflected
// An effect that is off reads neutral: no reflection, everything visible, no
// bounced light.
inline constexpr int tracedLightingRecordCount = 3;

struct TracedLightingComposeKernel final : GPU::ComputeProgram
{
    TracedLightingComposeKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::InputBuffer> reflections;
    GPU::Uniform<GPU::InputBuffer> shadows;
    GPU::Uniform<GPU::InputBuffer> occlusion;
    GPU::Uniform<GPU::InputBuffer> bounced;
    GPU::Uniform<GPU::OutputBuffer> traced;
    // x, y, z: 1 where reflections, shadows and occlusion are on; w: the
    // roughness reflections stop at.
    GPU::Uniform<GPU::Float4> effects;
    // 1 where global illumination is on.
    GPU::Uniform<GPU::Float> bouncedOn;

    EACP_SHADER(surfaces,
                reflections,
                shadows,
                occlusion,
                bounced,
                traced,
                effects,
                bouncedOn)

private:
    GPU::Float3 nearbyReflection();
};
} // namespace EACPModels::Blocks
