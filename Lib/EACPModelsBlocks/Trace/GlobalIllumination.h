#pragma once

#include "TraceTypes.h"

// One bounce of diffuse light. GlobalIlluminationRayKernel (SurfaceRays.h)
// sends rays over each surface's hemisphere; what they hit is shaded here with
// its diffuse colour and emission alone, lit by one light per hit, which a
// second trace tests for shadow, so that light does not bounce through walls:
//
//   ray kernel -> closest hit -> shading kernel -> any hit -> resolve kernel
//
// The light is drawn in proportion to what each would bring the hit
// unshadowed, and its contribution divided by that probability.
namespace EACPModels::Blocks
{
// Two float4 records per ray: (radiance that needs no shadow test, 1 for an
// active ray), (radiance the light ray's visibility scales, 0).
inline constexpr int globalIlluminationRadianceRecordCount = 2;

// Each ray's radiance, and the ray toward the light drawn for its hit
// (inactive where no light reaches it). A miss reads the environment at its
// blurriest level. A hit has no ambient light of its own, which would leak the
// sky indoors. Dispatched over the same grid as the rays' kernel.
struct GlobalIlluminationShadingKernel final : GPU::ComputeProgram
{
    GlobalIlluminationShadingKernel();

    void define() override;

    GPU::Uniform<GPU::InputBuffer> rays;
    GPU::Uniform<GPU::InputBuffer> hits;
    GPU::Uniform<GPU::InputBuffer> materials;
    GPU::Uniform<GPU::InputBuffer> lights;
    GPU::Uniform<GPU::OutputBuffer> radiance;
    GPU::Uniform<GPU::OutputBuffer> lightRays;
    GPU::Uniform<GPU::TextureCube> environment;
    // xyz: the tint, w: the cube's highest level.
    GPU::Uniform<GPU::Float4> environmentTint;
    // x: lights, y: materials (as floats), z: how far light rays start off
    // the hit, along its normal.
    GPU::Uniform<GPU::Float4> parameters;
    GPU::Uniform<GPU::UInt> frame;

    EACP_SHADER(rays,
                hits,
                materials,
                lights,
                radiance,
                lightRays,
                environment,
                environmentTint,
                parameters,
                frame)
};

// The mean radiance of a pixel's active rays with their light rays'
// visibility applied, w 1; zero where none was active. The rays being
// cosine-weighted, that mean is the irradiance over pi. A ray brighter than
// brightest (a luminance) is dimmed to it. Dispatched over the trace grid.
struct GlobalIlluminationResolveKernel final : GPU::ComputeProgram
{
    GlobalIlluminationResolveKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> radiance;
    GPU::Uniform<GPU::InputBuffer> visibility;
    GPU::Uniform<GPU::OutputBuffer> signal;
    GPU::Uniform<GPU::UInt> samples;
    GPU::Uniform<GPU::Float> brightest;

    EACP_SHADER(radiance, visibility, signal, samples, brightest)
};
} // namespace EACPModels::Blocks
