#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// The resolve TemporalAntialiasing draws, a triangle covering the new
// history. Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// Per pixel: the motion of the nearest surface in its 3x3 neighbourhood (so
// edges follow the object in front), last frame's result read there through
// a Catmull-Rom filter, clipped to the box the current neighbourhood spans
// in YCoCg (so what was uncovered or changed cannot ghost), then blended
// with the current frame, each side weighted by 1 / (1 + its luma) so a lone
// bright sample cannot flicker. Without a history, or where the history
// falls off the screen, the current frame alone. Near a dithered surface
// (ditheredCoverage) the current frame has a weight of its own. Prepare it into
// an RGBA16Float target with no blending.
struct TemporalResolveProgram final : ComposedProgram
{
    TemporalResolveProgram();

    EACP_SHADER(currentImage, historyImage, motionImage, texelSize, parameters)

    void define() override;

    // The scene as drawn this frame, the size of the target.
    GPU::Uniform<GPU::Texture2D> currentImage;

    // Last frame's result, the same size.
    GPU::Uniform<GPU::Texture2D> historyImage;

    // A G-buffer's motion target (GBufferTargets::getMotion), the same size.
    GPU::Uniform<GPU::Texture2D> motionImage;

    // xy: a texel in uv, zw: the size in texels.
    GPU::Uniform<GPU::Float4> texelSize;

    // x: the current frame's weight, y: 1 with a history to read, 0 without,
    // z: the current frame's weight near a dithered surface, w: the KeptDepth.
    GPU::Uniform<GPU::Float4> parameters;
};
} // namespace EACPModels::Blocks
