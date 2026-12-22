#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// What DepthPriming draws, a triangle covering the target. Header and
// define() only, for the shader tool.
namespace EACPModels::Blocks
{
// Writes the depth of what a G-buffer's motion target holds, a little further
// away than it was drawn, and the far plane where nothing was. Prepare it to
// write depth and no colour.
struct DepthPrimingProgram final : ComposedProgram
{
    DepthPrimingProgram();

    EACP_SHADER(motionImage, projectionTerms)

    void define() override;

    // GBufferTargets' motion target: the view depth in z.
    GPU::Uniform<GPU::Texture2D> motionImage;

    // The projection's third column's z and fourth column's z, and what the
    // view depth is scaled by.
    GPU::Uniform<GPU::Float4> projectionTerms;
};
} // namespace EACPModels::Blocks
