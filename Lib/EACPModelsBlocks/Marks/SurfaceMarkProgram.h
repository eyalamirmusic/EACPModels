#pragma once

#include "../Program/ComposedProgram.h"
#include "SurfaceMarkMesh.h"

// Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
// Draws a SurfaceMarkMesh as black with premultiplied alpha, which takes away
// a share of the light the surface under it already shows.
struct SurfaceMarkProgram final : ComposedProgram
{
    SurfaceMarkProgram();

    EACP_SHADER(viewProjection, eye, ageing, look)

    void define() override;

    GPU::Uniform<GPU::Float4x4> viewProjection;
    // xyz: the eye; w: SurfaceMarkSettings::pull.
    GPU::Uniform<GPU::Float4> eye;
    // The time now, one over the loop's seconds or 0 for none, and the ages a
    // mark starts to fade and is gone at.
    GPU::Uniform<GPU::Float4> ageing;
    // The darkness, the feather, the grain, and the loop's seconds.
    GPU::Uniform<GPU::Float4> look;
};
} // namespace EACPModels::Blocks
