#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// The three passes AutoExposure measures and adapts with, each a triangle
// covering the level it renders into, with no blending. Header and define()s
// only, for the shader tool.
namespace EACPModels::Blocks
{
// The scene into the first, square level: each texel the mean log2
// luminance of a 4 x 4 grid of bilinear taps over its share of the scene,
// each tap's luminance clamped to the range first. RGBA16Float, log2 in x.
struct LuminanceMeasureProgram final : ComposedProgram
{
    LuminanceMeasureProgram();

    EACP_SHADER(source, targetTexelSize, logRange)

    void define() override;

    GPU::Uniform<GPU::Texture2D> source;
    GPU::Uniform<GPU::Float2> targetTexelSize;
    // x: log2 of the minimum luminance, y: of the maximum.
    GPU::Uniform<GPU::Float2> logRange;
};

// How many times smaller each level is than the one before it.
inline constexpr auto luminanceReduction = 4;

// One level from the one four times its size: the mean of four bilinear taps,
// each at the corner a 2 x 2 quarter of the texels it covers share.
struct LuminanceReduceProgram final : ComposedProgram
{
    LuminanceReduceProgram();

    EACP_SHADER(source, targetTexelSize)

    void define() override;

    GPU::Uniform<GPU::Texture2D> source;
    GPU::Uniform<GPU::Float2> targetTexelSize;
};

// The 1 x 1 level and last frame's adapted log2 luminance into this frame's,
// as adaptLuminance does it, in an R32Float 1 x 1 target: a half float could
// not hold the small step a frame takes.
struct ExposureAdaptProgram final : ComposedProgram
{
    ExposureAdaptProgram();

    EACP_SHADER(measured, previous, parameters)

    void define() override;

    GPU::Uniform<GPU::Texture2D> measured;
    GPU::Uniform<GPU::Texture2D> previous;
    // x: the share of the gap closed when brightening, y: when darkening,
    // z: 1 with a previous value to adapt from, 0 to take the measured one.
    GPU::Uniform<GPU::Float4> parameters;
};
} // namespace EACPModels::Blocks
