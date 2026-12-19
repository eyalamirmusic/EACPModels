#pragma once

#include "TraceTypes.h"

// A denoised traced signal applied to a scene: multiplied in (ambient
// occlusion, shadow visibility) and added on (reflections), by strengths a
// game sets per frame. From a game's own program or kernel:
//
//   TraceCompositeUniforms traced;                    // a member
//   traced.visit(visitor);                            // in reflectMembers
//   auto lit = composeTraced(traced, scene, uv);      // in define()
//   traced.set(*denoiser.result(), 1.f, 0.f);         // each frame
//
// or TraceCompositeKernel, which is that over a whole image. The signal is
// sampled with a linear filter, so it may be traced at a lower resolution
// than the scene.
namespace EACPModels::Blocks
{
// Header-only, as the shader tool builds what holds one without linking this
// library.
struct TraceCompositeUniforms final
{
    TraceCompositeUniforms()
    {
        signal.sampling = GPU::TextureSampling {GPU::TextureFilter::Linear,
                                                GPU::TextureAddressMode::Clamp};
    }

    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksTraceSignal", signal);
        visitor("blocksTraceStrengths", strengths);
    }

    void set(const GPU::Texture& texture, float multiply, float add)
    {
        signal = texture;
        strengths = Vec4 {multiply, add, 0.f, 0.f};
    }

    GPU::Uniform<GPU::Texture2D> signal;
    // x: how far the scene is multiplied by the signal, y: how much of the
    // signal is added.
    GPU::Uniform<GPU::Float4> strengths;
};

// scene * lerp(1, signal, x) + signal * y, the signal read at uv.
GPU::Float3 composeTraced(TraceCompositeUniforms& traced,
                          const GPU::Float3& scene,
                          const GPU::Float2& uv);

// The composite over a whole image: the scene texture, read texel for texel,
// written to target (RGBA16Float, computeWrite) with the signal applied.
// Dispatched over the target's size.
struct TraceCompositeKernel final : GPU::ComputeProgram
{
    TraceCompositeKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        traced.visit(visitor);
        EACP_GPU_FIELDS(visitor, scene, target)
    }

    void define() override;

    TraceCompositeUniforms traced;
    GPU::Uniform<GPU::Texture2D> scene;
    GPU::Uniform<GPU::StorageTexture2D<GPU::TextureFormat::RGBA16Float>> target;
};
} // namespace EACPModels::Blocks
