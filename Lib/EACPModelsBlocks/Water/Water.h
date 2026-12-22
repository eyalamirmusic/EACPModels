#pragma once

#include "WaterField.h"

// A pool's water, procedural: a field of small waves, rings spreading from
// where drops fall, and the caustics they focus onto what lies below. The
// geometry stays flat; the ripples tilt the surface's normal, so they move
// what it reflects and refracts, and the caustics come from the same waves,
// so they move with them. Ripples carry no motion vectors.
namespace EACPModels::Blocks
{
// Drops falling on one point of the water, each sending out a packet of
// crests.
struct WaterRing
{
    // In the world's x and z.
    Vec2 centre;

    // In world units, before the rings spread.
    float height = 0.0008f;

    // Seconds between drops, and the share of it the first is late by.
    float period = 0.9f;
    float delay = 0.f;

    // How fast the rings spread, in world units per second.
    float speed = 0.28f;

    // The distance over which they fall to about a third.
    float reach = 0.7f;
};

inline constexpr int maxWaterRings = WaterField::ringCount;

struct WaterSettings
{
    bool enabled = false;

    // The still surface's world height, and the rectangle in x and z it
    // fills, which keeps the caustics inside the pool.
    float level = 0.f;
    Vec2 areaMinimum;
    Vec2 areaMaximum;

    // The longest wave's height and length in world units; the others are
    // shorter. The speed is a multiple of what gravity gives them.
    float waveHeight = 0.0012f;
    float waveLength = 0.55f;
    float waveSpeed = 0.6f;

    // The first maxWaterRings of them.
    Vector<WaterRing> rings;

    // How strongly the caustics show, 0 for none, 1 for all of it; how
    // sharply the waves focus them, 1 for as much as water does; and the
    // depth over which they fall to about a third.
    float causticStrength = 0.8f;
    float causticFocus = 3.f;
    float causticFadeDepth = 2.f;

    float ior = 1.33f;
};

// The uniforms' values at a time: phases hold the time wrapped to a turn.
// With the water disabled every height and the caustic strength are 0.
struct WaterValues
{
    // waves: [0] and [1] the eight waves' phases, [2] (wave number, wave
    // height, the warp's two phases), [3] (level, caustic strength, how far
    // a slope of 1 throws light per unit of depth, 1 / fade depth). ringPlaces:
    // [0] and [1] the rings' x, [2] and [3] their z. ringPhases: their
    // heights, then their phases. ringShapes: their wave numbers, then
    // 1 / reach. area: the least x and z, then the greatest. bending:
    // 1 / ior.
    Mat4 waves;
    Mat4 ringPlaces;
    Mat4 ringPhases;
    Mat4 ringShapes;
    Vec4 area;
    float inverseIor = 1.f;
};

WaterValues waterValues(const WaterSettings& water, float timeSeconds);

using WaterSample = WaterField::Sample<float>;

WaterSample waterSurfaceAt(const WaterValues& water, const Vec2& point);
Vec3 waterNormalAt(const WaterValues& water, const Vec2& point);

// What the direct light of a light in the direction toLight (a unit vector)
// is multiplied by at a world position: 1 outside the water, and near 1 on
// average below it.
float causticAt(const WaterValues& water, const Vec3& world, const Vec3& toLight);

struct WaterUniforms final
{
    using Pixel = WaterField::Footprint<GPU::Float>;

    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksWaterWaves", waves);
        visitor("blocksWaterRingPlaces", ringPlaces);
        visitor("blocksWaterRingPhases", ringPhases);
        visitor("blocksWaterRingShapes", ringShapes);
        visitor("blocksWaterArea", area);
        visitor("blocksWaterDraw", draw);
    }

    // For a draw that is the water's surface, or one that may lie under it.
    void set(const WaterValues& water, bool isSurface);

    GPU::Bool ripples() const { return draw.x() > 0.5f; }

    // Below the surface and inside its rectangle, on any other draw.
    GPU::Bool covers(const GPU::Float3& world) const;

    // The screen-space footprint of a fragment, which must be taken outside
    // any branch.
    static Pixel footprint(const GPU::Float3& world);

    // The unit normal tilted by the ripples, by less as the surface steepens.
    GPU::Float3 bend(const GPU::Float3& normal,
                     const GPU::Float3& world,
                     const Pixel& pixel) const;

    // causticAt, for a world position the water covers.
    GPU::Float caustic(const GPU::Float3& world,
                       const GPU::Float3& toLight,
                       const Pixel& pixel) const;

    WaterField::Inputs<GPU::Float, GPU::Float4> field() const;

    GPU::Uniform<GPU::Float4x4> waves;
    GPU::Uniform<GPU::Float4x4> ringPlaces;
    GPU::Uniform<GPU::Float4x4> ringPhases;
    GPU::Uniform<GPU::Float4x4> ringShapes;
    GPU::Uniform<GPU::Float4> area;

    // 1 on the water's surface, 1 on what may lie under it, 1 / ior.
    GPU::Uniform<GPU::Float4> draw;
};
} // namespace EACPModels::Blocks
