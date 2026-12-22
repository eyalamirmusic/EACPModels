#pragma once

#include "../Shelter/ShelterSampling.h"

// What rain leaves on the ground and the walls: porous surfaces darken and
// shine, water gathers in the hollows of what lies level, and drops ring in
// it while it rains.
namespace EACPModels::Blocks
{
struct Wetness final
{
    // How soaked what the rain reaches is, from 0 to 1; in between it is wet
    // in patches, as stone that dries.
    float wetness = 0.f;

    // How much of the level ground stands under water, from 0 to nearly all
    // of it at 1.
    float puddles = 0.f;

    // How hard it rains into the puddles.
    float rain = 0.f;

    // About how far apart the puddles are, in world units.
    float puddleSpacing = 1.7f;

    // Keeps dry what is under a roof; null for rain everywhere. The caller's,
    // and it must outlive the drawing.
    const ShelterMap* shelter = nullptr;

    bool isOn() const { return wetness > 0.f || puddles > 0.f; }
};

namespace Shading
{
struct WetSurface final
{
    GPU::Float3 colour;
    GPU::Float roughness;
    GPU::Float metallic;
    GPU::Float3 normal;
    // The share of the point under standing water.
    GPU::Float puddle;
};

// The slope of the rings drops make in shallow water, along world x and z.
GPU::Float2 dropRingSlope(const GPU::Float2& plan,
                          const GPU::Float& rain,
                          const GPU::Float& timeSeconds);
} // namespace Shading

struct WetnessUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksWetnessWeather", weather);
        visitor("blocksWetnessShape", shape);
        shelter.visit(visitor);
    }

    // With applies false the surface stays dry. shelterRecord is where the
    // shelter's heights start in the buffer read, in float4s.
    void set(const Wetness& wetness,
             float timeSeconds,
             bool applies = true,
             int shelterRecord = 0);

    GPU::Bool isOn() const { return shape.w() > 0.5f; }

    // A dry surface at `world` with rain on it. `facing` is its geometric
    // normal, `height` its height map's value or 0.5 without one (water
    // gathers where it is low), and `footprint` the size of a pixel on it in
    // world units, worked out outside any branch.
    Shading::WetSurface applyTo(const Shading::WetSurface& dry,
                                const GPU::InputBuffer& shelterHeights,
                                const GPU::Float3& world,
                                const GPU::Float3& facing,
                                const GPU::Float& height,
                                const GPU::Float& footprint) const;

    // x: the wetness, y: the puddles, z: the rain, w: the time.
    GPU::Uniform<GPU::Float4> weather;
    // x: puddles per unit of length, w: 1 when on.
    GPU::Uniform<GPU::Float4> shape;
    ShelterUniforms shelter;
};
} // namespace EACPModels::Blocks
