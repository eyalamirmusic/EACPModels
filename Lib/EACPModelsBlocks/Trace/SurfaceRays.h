#pragma once

#include "TraceSurfaces.h"
#include "TraceTypes.h"

// The secondary rays traced from surface records (TraceSurfaces.h): ambient
// occlusion and global illumination over the hemisphere, shadow rays toward
// lights and reflection rays. Each writes samplesPerPixel TraceRay records per pixel (and per
// light, for shadows), pixel-major: ray (pixel * lanes + lane) * samples +
// sample, lanes 1 except for shadows. Each is dispatched over a grid
// (width * lanes * samples) x height for a width x height trace grid, so a
// large image stays inside WebGPU's 65535 groups a dimension. Rays from a
// pixel with nothing in it, and rays with nothing to find, are inactive
// (tMax below tMin), which every trace reports as a miss and as visible.
//
// Each ray starts off its surface along the normal by bias.x + bias.y times
// the view depth, as far as a G-buffer's half-float depth needs.
namespace EACPModels::Blocks
{
// What every surface-ray kernel reads besides its own.
struct SurfaceRayUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksTraceSurfaces", surfaces);
        visitor("blocksTraceRays", rays);
        visitor("blocksTraceSamples", samples);
        visitor("blocksTraceFrame", frame);
        visitor("blocksTraceBias", bias);
    }

    void set(const GPU::Buffer& surfaceRecords,
             const GPU::Buffer& rayRecords,
             int samplesPerPixel,
             int frameIndex,
             float constantBias,
             float biasPerDepth)
    {
        surfaces = surfaceRecords;
        rays = rayRecords;
        samples = static_cast<std::uint32_t>(samplesPerPixel);
        frame = static_cast<std::uint32_t>(frameIndex);
        bias = Vec4 {constantBias, biasPerDepth, 0.f, 0.f};
    }

    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::OutputBuffer> rays;
    GPU::Uniform<GPU::UInt> samples;
    GPU::Uniform<GPU::UInt> frame;
    GPU::Uniform<GPU::Float4> bias;
};

// Cosine-weighted rays over each surface's hemisphere, parameters.x long.
struct OcclusionRayKernel final : GPU::ComputeProgram
{
    OcclusionRayKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        common.visit(visitor);
        EACP_GPU_FIELDS(visitor, parameters)
    }

    void define() override;

    SurfaceRayUniforms common;
    // x: the occlusion radius.
    GPU::Uniform<GPU::Float4> parameters;
};

// The same rays for global illumination, parameters.x long, drawn with random
// numbers of their own.
struct GlobalIlluminationRayKernel final : GPU::ComputeProgram
{
    GlobalIlluminationRayKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        common.visit(visitor);
        EACP_GPU_FIELDS(visitor, parameters)
    }

    void define() override;

    SurfaceRayUniforms common;
    // x: how far the light a surface gathers may come from.
    GPU::Uniform<GPU::Float4> parameters;
};

// Rays toward up to maxTracedShadowLights lights (TraceLights.h), one lane
// each, to a point drawn over the emitter (a cone for a directional light, a
// disk facing the surface for a point or spot one, the rectangle for a rect
// one), ending just short of it. A lane whose light index is below 0, or
// whose light is behind the surface, is inactive.
struct ShadowRayKernel final : GPU::ComputeProgram
{
    ShadowRayKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        common.visit(visitor);
        EACP_GPU_FIELDS(visitor, lights, lightIndices)
    }

    void define() override;

    SurfaceRayUniforms common;
    GPU::Uniform<GPU::InputBuffer> lights;
    // xyz: the light each lane traces toward, -1 for none (as floats); w: the
    // lanes a pixel has, 0 for all maxTracedShadowLights.
    GPU::Uniform<GPU::Float4> lightIndices;
};

// Reflection rays around the view's mirror direction: for a surface at most
// parameters.y rough, the mirror ray itself, once (the other samples
// inactive); up to parameters.x, a GGX-sampled one (sampleGgxVisibleNormal);
// rougher, none.
struct ReflectionRayKernel final : GPU::ComputeProgram
{
    ReflectionRayKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        common.visit(visitor);
        EACP_GPU_FIELDS(visitor, eye, parameters)
    }

    void define() override;

    SurfaceRayUniforms common;
    GPU::Uniform<GPU::Float4> eye;
    // x: the roughest surface traced, y: the roughest traced as a mirror.
    GPU::Uniform<GPU::Float4> parameters;
};
} // namespace EACPModels::Blocks
