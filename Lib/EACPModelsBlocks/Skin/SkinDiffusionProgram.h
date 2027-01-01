#pragma once

#include "../Program/ComposedProgram.h"
#include "../Program/FullscreenTriangle.h"

namespace EACPModels::Blocks
{
// One pass of SkinDiffusion, along the axis it is given: a triangle covering an
// RGBA16Float target the images' size. Header and define() only, for the shader
// tool.
struct SkinDiffusionProgram final : ComposedProgram
{
    SkinDiffusionProgram();

    EACP_SHADER(lightImage, albedoImage, taps, axis, spread)

    void define() override;

    GPU::Uniform<GPU::Texture2D> lightImage;
    GPU::Uniform<GPU::Texture2D> albedoImage;

    // A float4 a tap: its offset in scatter radii in x, its weights in yzw.
    GPU::Uniform<GPU::InputBuffer> taps;

    // xy: a pixel along the axis in uv, zw: the image's size in pixels.
    GPU::Uniform<GPU::Float4> axis;

    // x: the taps, y: the last one's offset in scatter radii, z: the depth
    // softness, w: the pixels along the axis to a metre, one metre away.
    GPU::Uniform<GPU::Float4> spread;
};
} // namespace EACPModels::Blocks
