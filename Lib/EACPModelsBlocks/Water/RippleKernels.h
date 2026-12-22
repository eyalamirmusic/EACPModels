#pragma once

#include "../Common.h"

// The ripple simulation's compute kernels, each dispatched over the grid's
// columns x rows. A cell's state is a float2 (height, velocity). The edges
// reflect: no water flows across them, so what flows between cells sums to
// nothing and the mean level stays.
namespace EACPModels::Blocks
{
// The frame's disturbances summed into one potential per cell.
struct RipplePotentialKernel final : GPU::ComputeProgram
{
    RipplePotentialKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> disturbances;
    GPU::Uniform<GPU::OutputBuffer> potential;
    GPU::Uniform<GPU::UInt> disturbanceCount;
    // The origin in xy, a cell's size in zw.
    GPU::Uniform<GPU::Float4> placement;

    EACP_SHADER(disturbances, potential, disturbanceCount, placement)
};

// Adds the potential's Laplacian to the heights, which moves water between
// cells without making any, whatever the potential and wherever the edges.
struct RippleDisturbKernel final : GPU::ComputeProgram
{
    RippleDisturbKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> previous;
    GPU::Uniform<GPU::InputBuffer> potential;
    GPU::Uniform<GPU::OutputBuffer> next;
    // 1 / dx^2, 1 / dz^2.
    GPU::Uniform<GPU::Float2> curvatureScale;

    EACP_SHADER(previous, potential, next, curvatureScale)
};

// One step of the damped wave equation, semi-implicit Euler: the velocity
// from the heights' Laplacian, then the height from the new velocity.
struct RippleStepKernel final : GPU::ComputeProgram
{
    RippleStepKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> previous;
    GPU::Uniform<GPU::OutputBuffer> next;
    // waveSpeed^2 * step / dx^2 and / dz^2, the share of velocity kept, and
    // the step in seconds.
    GPU::Uniform<GPU::Float4> motion;

    EACP_SHADER(previous, next, motion)
};
} // namespace EACPModels::Blocks
