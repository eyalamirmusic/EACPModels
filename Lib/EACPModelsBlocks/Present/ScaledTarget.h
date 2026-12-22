#pragma once

#include "../Temporal/TemporalUpscaling.h"
#include "UpscaleProgram.h"

#include <optional>

// Drawing a frame at fewer pixels and filling the frame from them, for a
// renderer without the depth and motion TemporalUpscaling needs. Each frame,
// with no pass open:
//
//   scaled.prepare(frame, renderScale);
//   {
//       auto pass = scaled.beginScenePass(frame, descriptor);
//       // the scene, through the pipelines that draw into the frame
//   }
//   if (scaled.isScaled())
//   {
//       auto pass = frame.beginPass();
//       scaled.present(pass);
//       // then, at full resolution, what the scale should not blur
//   }
//
// At full scale the scene pass is the frame's own, and no target is kept.
namespace EACPModels::Blocks
{
// The caller's passes into its frame. The target is made to match, so the
// scene's pipelines draw into either.
struct ScaledTargetSettings final
{
    bool operator==(const ScaledTargetSettings&) const = default;

    int sampleCount = 1;
    bool depth = true;
};

class ScaledTarget final
{
public:
    // Readies the target for this frame's size and format at renderScale
    // (clamped). Full scale drops it, and so does a target that could not be
    // made: the scene then draws at full scale.
    void prepare(const GPU::Frame& frame,
                 float renderScale,
                 const ScaledTargetSettings& settings = {});

    // Whether the scene draws into a target present() still has to show.
    bool isScaled() const;

    // What the scene pass draws at.
    UpscaleSize getInputSize() const;
    UpscaleSize getOutputSize() const;

    // The pass to draw the scene in: into the target while scaled, into the
    // frame otherwise.
    GPU::RenderPass beginScenePass(GPU::Frame& frame,
                                   const GPU::RenderPassDescriptor& descriptor = {});

    // Fills a pass over the frame, opened after the scene's ended. Does
    // nothing unless scaled.
    void present(GPU::RenderPass& pass);

    // The scene at the input size; null unless scaled.
    const GPU::Texture* getScene() const;

private:
    bool prepareProgram(GPU::TextureFormat format,
                        const ScaledTargetSettings& settings);
    bool prepareScene(GPU::TextureFormat format,
                      const ScaledTargetSettings& settings);

    std::optional<GPU::Texture> scene;
    OwningPointer<UpscaleProgram> program;
    GPU::TextureFormat preparedFormat = GPU::TextureFormat::BGRA8Unorm;
    GPU::TextureFormat sceneFormat = GPU::TextureFormat::BGRA8Unorm;
    ScaledTargetSettings preparedSettings;
    ScaledTargetSettings sceneSettings;
    UpscaleSize inputSize;
    UpscaleSize outputSize;
};
} // namespace EACPModels::Blocks
