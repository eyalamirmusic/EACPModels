#pragma once

#include "../Program/ComposedProgram.h"

// Rain on glass, procedural: hashed cells of beads that form, grow and dry
// on the glass, and drops that run downhill in columns, wiping the beads
// from the trail they leave. The pattern is laid out on the surface in world
// units, measured from the drawn object's origin along fixed level and
// downward directions, so it rides with a moving car. It bends
// the surface's normal, which tilts what the glass refracts and reflects.
// Moving drops carry no motion vectors, so temporal antialiasing smears them
// a little behind their run.
namespace EACPModels::Blocks
{
struct RainOnGlass
{
    bool enabled = false;

    // The share of cells holding a bead and of columns holding a running
    // drop, 0 to 1.
    float coverage = 0.6f;

    // A cell's size in world units: beads are a fraction of it, running
    // drops about one.
    float dropletSize = 0.012f;

    // How fast drops run, in world units per second.
    float runSpeed = 0.08f;

    // How far drops bend the normal, 0 for flat glass.
    float tilt = 0.6f;

    // The world direction drops run toward, projected onto the glass.
    Vec3 down {0.f, -1.f, 0.f};
};

// The uniforms' values: parameters (coverage, 1 / dropletSize, runSpeed in
// cells per second, time in seconds), shape (down in xyz, tilt in w). While
// disabled, or where it does not apply, the coverage and tilt are 0.
struct RainOnGlassValues
{
    Vec4 parameters;
    Vec4 shape;
};

RainOnGlassValues
    rainOnGlassValues(const RainOnGlass& rain, float timeSeconds, bool applies);

namespace Shading
{
// The slope of the rain's water at a point of the glass, along `side` and
// downhill, in cell units: zero on dry glass.
GPU::Float2 rainSlope(const GPU::Float2& cellPosition,
                      const GPU::Float& coverage,
                      const GPU::Float& runCells,
                      const GPU::Float& timeSeconds);
} // namespace Shading

struct RainOnGlassUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksRainParameters", parameters);
        visitor("blocksRainShape", shape);
    }

    void set(const RainOnGlass& rain, float timeSeconds, bool applies)
    {
        auto values = rainOnGlassValues(rain, timeSeconds, applies);
        parameters = values.parameters;
        shape = values.shape;
    }

    GPU::Bool active() const { return shape.w() > 0.f; }

    // The normal bent by the water, for a surface at `world` whose drawn
    // object stands at `origin`; `normal` is the unit normal to bend.
    GPU::Float3 bend(const GPU::Float3& normal,
                     const GPU::Float3& world,
                     const GPU::Float3& origin) const;

    // Where `offset` from the object's origin falls in the pattern, in world
    // units: along a level axis and down along gravity, or along both level
    // axes on glass lying nearly flat. The axes are fixed, not the glass's
    // own, since on curved glass the offset runs along the normal.
    GPU::Float2 rainCellPosition(const GPU::Float3& normal,
                                 const GPU::Float3& offset) const;

    GPU::Uniform<GPU::Float4> parameters;
    GPU::Uniform<GPU::Float4> shape;
};
} // namespace EACPModels::Blocks
