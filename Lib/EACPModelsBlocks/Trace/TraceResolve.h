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

    EACP_SHADER(visibility, surfaces, signal, samples, lanes)
};

// The mean radiance of a pixel's active rays (ReflectionShadingKernel's
// records), w 1; zero where none was active.
struct RadianceResolveKernel final : GPU::ComputeProgram
{
    RadianceResolveKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> radiance;
    GPU::Uniform<GPU::OutputBuffer> signal;
    GPU::Uniform<GPU::UInt> samples;

    EACP_SHADER(radiance, signal, samples)
};

// The traced lighting a renderer's shader reads, three float4 records per
// trace pixel:
//   (reflected radiance, its weight)   the weight 0 where no reflection was
//                                      traced, fading to 0 toward the
//                                      roughness cutoff
//   (visibility of lights 0-2, occlusion)
//   (view depth, 0, 0, 0)              -1 where nothing was drawn, for an
//                                      upsample that keeps to its surface
// An effect that is off reads neutral: no reflection, everything visible.
inline constexpr int tracedLightingRecordCount = 3;

struct TracedLightingComposeKernel final : GPU::ComputeProgram
{
    TracedLightingComposeKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::InputBuffer> reflections;
    GPU::Uniform<GPU::InputBuffer> shadows;
    GPU::Uniform<GPU::InputBuffer> occlusion;
    GPU::Uniform<GPU::OutputBuffer> traced;
    // x, y, z: 1 where reflections, shadows and occlusion are on; w: the
    // roughness reflections stop at.
    GPU::Uniform<GPU::Float4> effects;

    EACP_SHADER(surfaces, reflections, shadows, occlusion, traced, effects)
};
} // namespace EACPModels::Blocks
