#pragma once

#include "../Program/ComposedProgram.h"
#include "LensSettings.h"

// The pass Bloom draws a lens's streaks with, a triangle covering the level
// they are added to. Header and define()s only, for the shader tool.
namespace EACPModels::Blocks
{
inline constexpr int maxLensStreakLines = 3;

// The taps along one arm, evenly spaced.
inline constexpr int lensStreakTaps = 20;

// How much of a source tap `tap` along an arm shows, falling to nothing at the
// arm's end; the two arms of a line add up to 1.
float lensStreakWeight(int tap);

// 1 to maxLensStreakLines, each line two of the star's points.
int lensStreakLines(const LensStreakSettings& settings);

// The uv between one line's taps, for a scene of width x height.
Vec2 lensStreakStep(const LensStreakSettings& settings,
                    int line,
                    int width,
                    int height);

// Each pixel gathers the bright pass along the lines that cross it. Prepare
// it into an RGBA16Float target with additive blending.
struct LensStreakProgram final : ComposedProgram
{
    LensStreakProgram();

    void reflectMembers(GPU::ShaderVisitor& visitor) override;

    void define() override;

    GPU::Uniform<GPU::Texture2D> source;
    GPU::Uniform<GPU::Float2> targetTexelSize;
    // xy: the uv between taps, z: 1 to draw the line.
    Array<GPU::Uniform<GPU::Float4>, maxLensStreakLines> lines;
    GPU::Uniform<GPU::Float> intensity;
    GPU::Uniform<GPU::Float> threshold;
};
} // namespace EACPModels::Blocks
