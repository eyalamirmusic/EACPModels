#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// What ScaledTarget presents with, a triangle covering the target. Header
// and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// A Catmull-Rom filter held inside the range of the four texels around each
// pixel, so edges stay sharper than bilinear's without a ring beside them.
// At the image's own size it copies it.
struct UpscaleProgram final : ComposedProgram
{
    UpscaleProgram();

    EACP_SHADER(image, texelSize, outputTexelSize)

    void define() override;

    GPU::Uniform<GPU::Texture2D> image;

    // xy: a texel of the image in uv, zw: its size in texels.
    GPU::Uniform<GPU::Float4> texelSize;

    // xy: 1 over the size of the target drawn into.
    GPU::Uniform<GPU::Float4> outputTexelSize;
};
} // namespace EACPModels::Blocks
