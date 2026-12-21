#pragma once

#include "../Common.h"

// Exponential height fog, aerial-perspective style: a haze whose density is
// `density` per world unit at `baseHeight` and below, thinning by
// exp(-heightFalloff * height above it), integrated along each view ray from
// `start` units out. Distant geometry and the sky toward the horizon fade
// into `colour`; looking toward the sun it brightens by `sunColour`.
// HazeUniforms (SceneUniforms.h) applies it in a shader; these are the same
// sums on the CPU.
namespace EACPModels::Blocks
{
struct Haze final
{
    Vec3 colour {0.7f, 0.75f, 0.8f};
    float start = 12.f;
    float density = 0.055f;
    float heightFalloff = 0.09f;
    float baseHeight = 0.f;

    // Added to the colour looking toward the sun, by
    // max(dot(view, towardSun), 0) ^ sunExponent; black for none.
    Vec3 towardSun {0.f, 1.f, 0.f};
    Vec3 sunColour {0.f, 0.f, 0.f};
    float sunExponent = 8.f;
};

// A haze a renderer may leave off: while disabled its uniforms hold no
// density, so a program applying it leaves every colour as it was.
struct FogSettings
{
    bool enabled = false;
    Haze haze;

    // Take towardSun from the scene's first directional light, where a
    // renderer has one.
    bool sunFromLight = true;
};

// How far a sky's view ray runs through the haze.
inline constexpr float hazeSkyDistance = 10000.f;

// The haze's optical depth between the eye and a point.
float hazeOpticalDepth(const Haze& haze, const Vec3& eye, const Vec3& world);

// The share of a point's colour the haze replaces: 1 - exp(-depth).
float hazeAmount(const Haze& haze, const Vec3& eye, const Vec3& world);

// The same toward the sky, along a unit direction.
float hazeAmountToward(const Haze& haze, const Vec3& eye, const Vec3& direction);

// The haze's colour seen along a unit direction, with its sun glow.
Vec3 hazeColourToward(const Haze& haze, const Vec3& direction);

// A point's colour seen through the haze.
Vec3 applyHaze(const Haze& haze,
               const Vec3& colour,
               const Vec3& eye,
               const Vec3& world);
} // namespace EACPModels::Blocks
