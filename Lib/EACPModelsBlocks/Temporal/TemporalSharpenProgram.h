#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// The sharpening TemporalAntialiasing draws after its resolve, a triangle
// covering the target. Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// Each pixel moves away from the mean of its four neighbours (at full
// strength, the 5 / -1 cross of a classic sharpen), then is held inside the
// range that cross spans, so an edge steepens without a ring or halo and a
// flat area is left alone. Prepare it into an RGBA16Float target with no
// blending.
struct TemporalSharpenProgram final : ComposedProgram
{
    TemporalSharpenProgram();

    EACP_SHADER(image, texelSize, parameters)

    void define() override;

    // The resolved frame, the size of the target.
    GPU::Uniform<GPU::Texture2D> image;

    // xy: a texel in uv, zw: the size in texels.
    GPU::Uniform<GPU::Float4> texelSize;

    // x: the strength, 0 (a copy) to 1.
    GPU::Uniform<GPU::Float4> parameters;
};
} // namespace EACPModels::Blocks
