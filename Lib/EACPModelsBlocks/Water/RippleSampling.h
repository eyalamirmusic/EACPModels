#pragma once

#include "RippleMaths.h"

// Reading the ripples from a shader of any stage: one storage buffer and two
// float4s. A program holds a RippleReceiver, or keeps what RippleLookup needs
// wherever it likes and hands it over as expressions.
//
// Points are world (x, z). Outside the water the nearest edge is read;
// ripplesCover tells whether a point is inside.
namespace EACPModels::Blocks
{
struct RippleLookup final
{
    GPU::InputBuffer field;
    // RippleField's placement and grid.
    GPU::Float4 placement;
    GPU::Float4 grid;
};

struct RippleSample final
{
    // The unit normal of the water, its slopes scaled by steepness.
    GPU::Float3 normal(const GPU::Float& steepness) const;
    GPU::Float3 normal() const;

    // World units above the still level, and world units per second.
    GPU::Float height;
    GPU::Float velocity;
    // The height's change per world unit along x and z.
    GPU::Float2 slope;
};

// Whether there is a field and the point lies in its rectangle.
GPU::Bool ripplesCover(const RippleLookup& lookup, const GPU::Float2& world);

// The height alone, bilinear: four reads.
GPU::Float sampleRippleHeight(const RippleLookup& lookup, const GPU::Float2& world);

// Height, velocity and slope, all bilinear: twelve reads.
RippleSample sampleRipples(const RippleLookup& lookup, const GPU::Float2& world);

struct RippleReceiver final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksRippleField", field);
        visitor("blocksRipplePlacement", placement);
        visitor("blocksRippleGrid", grid);
    }

    // The program has to be given some storage buffer even when the field has
    // none, though ripplesCover is then false everywhere.
    void set(const RippleField& ripples)
    {
        if (ripples.buffer != nullptr)
            field = *ripples.buffer;

        placement = ripples.placement;
        grid = ripples.grid;
    }

    RippleLookup lookup() const { return {field, placement, grid}; }

    GPU::Uniform<GPU::InputBuffer> field;
    GPU::Uniform<GPU::Float4> placement;
    GPU::Uniform<GPU::Float4> grid;
};
} // namespace EACPModels::Blocks
