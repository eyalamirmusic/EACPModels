#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// The pass DepthOfField draws, a triangle covering the blurred image. Header
// and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// The taps the gather reads around each pixel, on a golden-angle spiral that
// fills the disk of the widest blur evenly.
inline constexpr int depthOfFieldTaps = 40;

// A single-pass scatter-as-gather bokeh (after Gustafsson's): each pixel
// averages the taps whose own circle of confusion reaches it, so a blurred
// foreground spreads over what is behind it, while a tap behind the pixel
// spreads no wider than twice the pixel's own blur, so a sharp subject does
// not bleed into the background. Depth comes from a G-buffer's motion target
// (its view depth in z), or from a temporal history that keeps it (FocusDepth).
// Prepare it into an RGBA16Float target.
struct DepthOfFieldProgram final : ComposedProgram
{
    DepthOfFieldProgram();

    EACP_SHADER(sceneImage, depthImage, texelSize, lens)

    void define() override;

    GPU::Uniform<GPU::Texture2D> sceneImage;
    GPU::Uniform<GPU::Texture2D> depthImage;

    // xy: a texel in uv, zw: the size in texels.
    GPU::Uniform<GPU::Float4> texelSize;

    // x: circleOfConfusionScale, y: the focus distance, z: the widest radius
    // in pixels, w: 1 where depthImage holds one over the depth in its alpha.
    GPU::Uniform<GPU::Float4> lens;
};
} // namespace EACPModels::Blocks
