#pragma once

#include "GBufferEncoding.h"

#include <optional>
#include <string_view>

// The two RGBA16Float targets of a thin G-buffer and the depth they share
// (the first target's), single-sampled at the scene's size: a game draws its
// opaque geometry into them before the scene, with programs that write
// makeGBufferTexels, and later passes read them (TemporalAntialiasing reads
// the motion target). 16 bytes a pixel across both, inside WebGPU's default
// 32 a sample.
//
//   gBuffer.prepare(width, height);
//   {
//       auto pass = gBuffer.beginPass(frame);
//       // draw, with pipelines from gBuffer.makePipeline()
//   }
namespace EACPModels::Blocks
{
inline constexpr auto gBufferFormat = GPU::TextureFormat::RGBA16Float;

class GBufferTargets final
{
public:
    // Makes the targets, or keeps them when they are already this size. False
    // when the size is empty or a target could not be made. With
    // sampleableDepth the depth outlives the pass, for later passes and
    // TemporalUpscaling to read through getSurface().
    bool prepare(int width, int height, bool sampleableDepth = false);

    // Drops the targets.
    void release();

    bool isValid() const;
    int getWidth() const;
    int getHeight() const;

    // Clears both targets and the depth, and opens the pass over them.
    GPU::RenderPass beginPass(GPU::Frame& frame,
                              std::string_view label = "G-buffer") const;

    // The pipeline state of a program drawing into that pass: both formats,
    // single-sampled, a LessEqual depth test that writes. Culling and
    // topology are the caller's.
    static GPU::RenderPipelineDescriptor makePipeline();

    bool hasSampleableDepth() const;

    // Null until prepared. It carries the depth.
    const GPU::Texture* getSurface() const;
    const GPU::Texture* getMotion() const;

private:
    std::optional<GPU::Texture> surface;
    std::optional<GPU::Texture> motion;
};
} // namespace EACPModels::Blocks
