#pragma once

#include "RippleSampling.h"
#include "WindWaves.h"

// The caustics' compute kernels. A grid of photons falls on the surface, each
// is bent into the water and mirrored off it, and lands on the four layers'
// cells by adding to whole numbers: where the surface gathers light many land
// together, and none are lost, so a layer's mean stays 1.
//
// A photon's place is kept as where the sun's straight way back to the surface
// from it would start, so still water leaves every photon where it fell.
namespace EACPModels::Blocks
{
inline constexpr int causticLayers = 4;

// A photon grid cell's worth of light, in the whole numbers it is added in.
inline constexpr float causticPhotonUnits = 4096.f;

// Photons per cell along each side.
inline constexpr int causticPhotonsPerSide = 3;

// Dispatched over columns x rows.
struct CausticClearKernel final : GPU::ComputeProgram
{
    CausticClearKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::AtomicBuffer> photons;

    EACP_SHADER(photons)
};

// Dispatched over the photons, causticPhotonsPerSide times the cells a side.
struct CausticPhotonKernel final : GPU::ComputeProgram
{
    CausticPhotonKernel() { compile(); }

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        ripples.visit(visitor);
        wind.visit(visitor);
        EACP_GPU_FIELDS(visitor, photons, placement, grid, sun, drift, layers)
    }

    void define() override;

    RippleReceiver ripples;
    WindWaveUniforms wind;
    GPU::Uniform<GPU::AtomicBuffer> photons;
    // The origin in xy, a cell's size in zw.
    GPU::Uniform<GPU::Float4> placement;
    // Columns and rows.
    GPU::Uniform<GPU::Float4> grid;
    // The way the sun travels in xyz, the ripples' steepness in w.
    GPU::Uniform<GPU::Float4> sun;
    // CausticField's.
    GPU::Uniform<GPU::Float4> drift;
    GPU::Uniform<GPU::Float4> layers;
};

// The photons as light, one float4 per cell, smoothed over a cell or so.
struct CausticResolveKernel final : GPU::ComputeProgram
{
    CausticResolveKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::UIntInputBuffer> photons;
    GPU::Uniform<GPU::OutputBuffer> light;
    // The record the first cell is written to.
    GPU::Uniform<GPU::UInt> start;

    EACP_SHADER(photons, light, start)
};
} // namespace EACPModels::Blocks
