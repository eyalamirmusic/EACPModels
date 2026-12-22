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

    // Like beginPass, but keeps the depth for a later resumePass, so the
    // caller can copy the targets between the two (snapshotMotion).
    GPU::RenderPass beginResumablePass(GPU::Frame& frame,
                                       std::string_view label = "G-buffer") const;

    // Draws on over what a resumable pass left, clearing nothing.
    GPU::RenderPass resumePass(GPU::Frame& frame,
                               std::string_view label = "G-buffer, resumed") const;

    // Copies the motion target as it stands, with no pass open, for a reader
    // that should not see what is drawn after it: DepthOfField looking past
    // thin glass drawn in a resumed pass. False when the copy can't be made.
    bool snapshotMotion(GPU::Frame& frame);

    // Copies both targets as they stand, with no pass open: the layer
    // TracedLighting traces from before glass is drawn over it in a resumed
    // pass. getMotionSnapshot reads the motion half.
    bool snapshotLayer(GPU::Frame& frame);

    // Copies the motion target apart from those two, for a frame that needs
    // it both before any glass (DepthPriming) and before its thin glass.
    bool snapshotSolid(GPU::Frame& frame);

    // The pipeline state of a program drawing into that pass: both formats,
    // single-sampled, a LessEqual depth test that writes. Culling and
    // topology are the caller's.
    static GPU::RenderPipelineDescriptor makePipeline();

    bool hasSampleableDepth() const;

    // Null until prepared. It carries the depth.
    const GPU::Texture* getSurface() const;
    const GPU::Texture* getMotion() const;

    // The last snapshotMotion or snapshotLayer copy; null before one.
    const GPU::Texture* getMotionSnapshot() const;

    // The last snapshotLayer's surface copy, without the depth; null before one.
    const GPU::Texture* getSurfaceSnapshot() const;

    // The last snapshotSolid copy; null before one.
    const GPU::Texture* getSolidSnapshot() const;

private:
    GPU::RenderPass openPass(GPU::Frame& frame,
                             std::string_view label,
                             bool clear,
                             GPU::DepthAction depthAction) const;

    bool copyInto(GPU::Frame& frame,
                  const GPU::Texture& source,
                  std::optional<GPU::Texture>& snapshot) const;

    std::optional<GPU::Texture> surface;
    std::optional<GPU::Texture> motion;
    std::optional<GPU::Texture> motionSnapshot;
    std::optional<GPU::Texture> surfaceSnapshot;
    std::optional<GPU::Texture> solidSnapshot;
};
} // namespace EACPModels::Blocks
