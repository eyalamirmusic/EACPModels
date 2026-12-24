#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

// The three passes MotionBlur draws, each a triangle covering its target.
// Header and define() only, for the shader tool. They read a G-buffer's
// motion target (motion in uv in xy, view depth in z) at any size, by uv.
namespace EACPModels::Blocks
{
// Each texel of a row target takes the longest streak among the pixels of its
// tile that lie in its row: the streak in pixels in xy, its length in z.
// Prepare it into an RGBA16Float target one texel a tile across and one a
// pixel down.
struct MotionBlurRowProgram final : ComposedProgram
{
    MotionBlurRowProgram();

    EACP_SHADER(motionImage, image, streak)

    void define() override;

    GPU::Uniform<GPU::Texture2D> motionImage;

    // xy: a pixel of the blurred image in uv, zw: its size in pixels.
    GPU::Uniform<GPU::Float4> image;

    // x: the shutter fraction, y: the longest streak in pixels, z: the tile
    // side in pixels.
    GPU::Uniform<GPU::Float4> streak;
};

// Each texel of a tile target takes the longest streak among its tile's rows,
// as MotionBlurRowProgram left them. Prepare it into an RGBA16Float target,
// one texel a tile.
struct MotionBlurTileProgram final : ComposedProgram
{
    MotionBlurTileProgram();

    EACP_SHADER(rowImage, rows)

    void define() override;

    GPU::Uniform<GPU::Texture2D> rowImage;

    // xy: a texel of the row target in uv, z: the tile side in pixels, w: the
    // rows.
    GPU::Uniform<GPU::Float4> rows;
};

// The gather: each pixel averages taps along the longest streak among its
// tile and the eight around it, each weighted by motionBlurTapWeight, so a
// moving foreground smears over what is behind it while a still one stays
// sharp. Prepare it into an RGBA16Float target the scene's size.
struct MotionBlurProgram final : ComposedProgram
{
    MotionBlurProgram();

    EACP_SHADER(sceneImage, motionImage, tileImage, image, streak, tiles)

    void define() override;

    GPU::Uniform<GPU::Texture2D> sceneImage;
    GPU::Uniform<GPU::Texture2D> motionImage;
    GPU::Uniform<GPU::Texture2D> tileImage;

    // As MotionBlurRowProgram's.
    GPU::Uniform<GPU::Float4> image;

    // x: the shutter fraction, y: the longest streak in pixels, z: the tile
    // side in pixels, w: the taps.
    GPU::Uniform<GPU::Float4> streak;

    // xy: the tiles across and down, z: the depth softness.
    GPU::Uniform<GPU::Float4> tiles;
};
} // namespace EACPModels::Blocks
