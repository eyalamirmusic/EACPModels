#pragma once

#include "DepthPrimingProgram.h"

namespace EACPModels::Blocks
{
// Starts a scene pass off with the depth a G-buffer prepass already found, so
// a LessEqual depth test turns hidden surfaces away before they are shaded:
//
//   auto pass = frame.beginPass(sceneTarget);
//   priming.draw(pass, *gBuffer.getMotion(), projection, colourFormat);
//   ... the same opaque geometry, through the same jittered projection
//
// The depth is laid down slightly behind the surfaces (viewDepthMargin), as
// the G-buffer keeps it in half floats and the scene's own program need not
// land on it to the bit; the scene's draws go on writing their own. The motion
// target must hold nothing the pass draws later over what is behind it, such
// as glass: hand over the copy from before the glass was drawn.
class DepthPriming
{
public:
    static constexpr auto viewDepthMargin = 0.002f;

    // Whether depths can be told from a projection's view depth: a
    // perspective one with near at 0 and far at 1.
    static bool worksWith(const Mat4& projection);

    // First thing in a single-sampled pass with a depth buffer, the size of
    // the motion target. False when it drew nothing.
    bool draw(GPU::RenderPass& pass,
              const GPU::Texture& motion,
              const Mat4& projection,
              GPU::PixelFormat colourFormat);

private:
    OwningPointer<DepthPrimingProgram> program;
    GPU::PixelFormat preparedFormat = GPU::PixelFormat::BGRA8Unorm;
};
} // namespace EACPModels::Blocks
