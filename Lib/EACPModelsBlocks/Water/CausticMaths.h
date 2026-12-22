#pragma once

#include "RippleMaths.h"
#include "WindWaves.h"

// The caustics' arithmetic, without a device: the grid the light is gathered
// on, which way a sun travels once it is bent into still water or mirrored
// off it, and what the receivers are handed.
//
// Every Vec2 holds a world x in x and a world z in y, as the ripples' do.
namespace EACPModels::Blocks
{
struct CausticSettings
{
    // The water's rectangle, and the height of the still surface.
    Vec2 origin {-4.f, -6.f};
    Vec2 size {8.f, 12.f};
    float level = 0.f;

    int columns = 341;
    int rows = 512;

    // The way the sunlight travels.
    Vec3 sunTravel {0.f, -1.f, 0.f};

    // The two depths under the surface, and the two heights over it, the light
    // is gathered at. Receivers between them blend, and so do those between
    // the surface, where the light is still even, and the nearer. Mirroring
    // turns light eight times as far as bending does, so the heights are low:
    // much higher the web tangles into spots.
    Vec2 depths {0.6f, 2.f};
    Vec2 heights {0.3f, 0.9f};

    // The surface: its ripples' slopes scaled by rippleSteepness, as it is
    // drawn, and its wind.
    float rippleSteepness = 1.f;
    WindWaves wind;

    // What the water takes out of the light, per world unit and channel.
    Vec3 extinction {0.304f, 0.086f, 0.09f};

    // How far the light departs from even: 1 as water does, 0 not at all.
    float strength = 1.f;

    // Scales the light mirrored off the surface, which fades by 1/e over
    // reflectedReach units of its way.
    float reflectedStrength = 1.f;
    float reflectedReach = 6.f;
};

// The settings over a rectangle with nearly square cells: 256, 512 or 768 of
// them along its longer side.
CausticSettings makeCausticSettings(const Vec2& origin,
                                    const Vec2& size,
                                    RippleQuality quality = RippleQuality::Medium);

// The settings with every value brought into the range the kernels run on.
CausticSettings sanitizeCausticSettings(const CausticSettings& settings);

// How much of the caustics there is for the sun's height: 0 from about a
// degree over the water down and 1 from seven up, so a setting sun takes them
// along instead of switching them off.
float causticPresence(const Vec3& sunTravel);

// Whether the sun stands high enough over the water for any caustics.
bool reachesWater(const Vec3& sunTravel);

// A direction down through still water's surface, from a unit one over it.
Vec3 refractIntoWater(const Vec3& travel);

// The world (x, z) a direction moves by per unit of height.
Vec2 driftPerHeight(const Vec3& direction);

// The caustics as the shaders read them (CausticSampling.h).
struct CausticField
{
    bool isOn() const { return buffer != nullptr; }

    // One float4 per cell, cell (x, z) at z * columns + x: the light at the
    // shallow and the deep depth in xy, that mirrored to the low and the high
    // height in zw, each over what still water would give.
    const GPU::Buffer* buffer = nullptr;
    // The origin in xy, the cells per world unit in zw.
    Vec4 placement;
    // Columns, rows, the level, 1 with a buffer.
    Vec4 grid;
    // The bent sun's drift per unit of depth in xy, the mirrored one's per
    // unit of height in zw.
    Vec4 drift;
    // The two depths, then the two heights.
    Vec4 layers;
    // The medium's extinction in xyz, and the bent sun's way per unit of
    // depth in w.
    Vec4 medium;
    // The direction toward the sun's mirror image in xyz, and the share of
    // the light the surface mirrors in w.
    Vec4 mirror;
    // The strength, the mirrored light's reach, the first cell's record in the
    // buffer, causticPresence.
    Vec4 look;
};

CausticField makeCausticField(const CausticSettings& settings,
                              const GPU::Buffer* buffer,
                              int firstRecord = 0);
} // namespace EACPModels::Blocks
