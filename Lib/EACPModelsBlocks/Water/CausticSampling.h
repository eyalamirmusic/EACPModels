#pragma once

#include "CausticMaths.h"

// Reading the caustics from a shader of any stage: one storage buffer and
// seven float4s. Multiply the sun's light by lightBelow under the water, and
// add the sun's light times lightAbove, from the mirror image of the sun,
// over it. Both are to be read behind the isUnder and isOver tests.
//
// A program holds a CausticReceiver, or CausticUniforms alone where the map
// shares a buffer it has already (WaterCaustics' leading records).
namespace EACPModels::Blocks
{
struct CausticUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksCausticPlacement", placement);
        visitor("blocksCausticGrid", grid);
        visitor("blocksCausticDrift", drift);
        visitor("blocksCausticLayers", layers);
        visitor("blocksCausticMedium", medium);
        visitor("blocksCausticMirror", mirror);
        visitor("blocksCausticLook", look);
    }

    void set(const CausticField& field)
    {
        placement = field.placement;
        grid = field.grid;
        drift = field.drift;
        layers = field.layers;
        medium = field.medium;
        mirror = field.mirror;
        look = field.look;
    }

    // Whether there are caustics and the point stands in the water.
    GPU::Bool isUnder(const GPU::Float3& world) const;

    // Whether there are caustics and the point lies over the water's level,
    // where the light mirrored off the water could reach it.
    GPU::Bool isOver(const GPU::Float3& world) const;

    // The sun's light at a point under the water, over what it would be
    // under still water.
    GPU::Float lightBelow(const GPU::InputBuffer& map,
                          const GPU::Float3& world) const;

    // What the medium leaves of the sun's light on its way down to a point.
    GPU::Float3 transmittance(const GPU::Float3& world) const;

    // The same over what it leaves of light straight down, for a surface
    // that is dimmed by its depth already.
    GPU::Float3 slantTransmittance(const GPU::Float3& world) const;

    // Where on the surface the mirrored sunlight reaching a point came from.
    GPU::Float3 mirroredFrom(const GPU::Float3& world) const;

    // The share of the sun's light mirrored to a point over the water: 0
    // where the way back misses the surface.
    GPU::Float lightAbove(const GPU::InputBuffer& map,
                          const GPU::Float3& world) const;

    // How much of all this there is: 0 for a sun on the horizon, 1 for one
    // well over it. lightBelow, slantTransmittance and lightAbove count it;
    // transmittance does not.
    GPU::Float presence() const { return look.w(); }

    // Toward the sun's mirror image, from a point over the water.
    GPU::Float3 towardMirroredSun() const { return mirror.xyz(); }

    // CausticField's.
    GPU::Uniform<GPU::Float4> placement;
    GPU::Uniform<GPU::Float4> grid;
    GPU::Uniform<GPU::Float4> drift;
    GPU::Uniform<GPU::Float4> layers;
    GPU::Uniform<GPU::Float4> medium;
    GPU::Uniform<GPU::Float4> mirror;
    GPU::Uniform<GPU::Float4> look;

private:
    GPU::Float4 layersAt(const GPU::InputBuffer& map,
                         const GPU::Float2& surface) const;
};

struct CausticReceiver final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksCaustics", map);
        water.visit(visitor);
    }

    // The program has to be given some storage buffer even without caustics.
    void set(const CausticField& field, const GPU::Buffer& standIn)
    {
        map = field.isOn() ? *field.buffer : standIn;
        water.set(field);
    }

    GPU::Uniform<GPU::InputBuffer> map;
    CausticUniforms water;
};
} // namespace EACPModels::Blocks
