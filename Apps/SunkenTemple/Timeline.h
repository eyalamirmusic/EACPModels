#pragma once

#include "LoopSpline.h"

namespace SunkenTempleDemo
{
// What the sky, the air and the water are doing at one moment of the loop.
struct TempleMoment
{
    Vec3 towardSun;
    Vec3 towardMoon;

    // 0 clear, 1 a closed storm sky.
    float overcast = 0.f;

    // The atmosphere's turbidity, and the mist lying in the courtyard as a
    // share of its thickest.
    float turbidity = 2.f;
    float mist = 0.f;

    // 0 still to 1 a gale: the waves, the clouds, the plants and the slant of
    // the rain follow it.
    float wind = 0.f;

    // 0 dry to 1 a downpour: the streaks, the splashes and the rings in the
    // water.
    float rain = 0.f;

    // 0 dry to 1 soaked, drying slowly after the rain, and how much of the
    // paving stands under water.
    float wetness = 0.f;
    float puddles = 0.f;

    // 0 by day to 1 by night, for the glyphs.
    float glow = 0.f;

    // Each from 0, none, to 1: the water the guardian pours, the fires in the
    // braziers, the fireflies, the falling leaves and the mist that lies on
    // the pool.
    float waterfall = 0.f;
    float fire = 0.f;
    float fireflies = 0.f;
    float leaves = 0.f;
    float poolMist = 0.f;

    // Exposure compensation over what auto-exposure chooses.
    float exposure = 1.f;
};

// The loop's day, the same at loopSeconds as at 0.
TempleMoment momentAt(float seconds);

// The radiance-free unit vector at a compass azimuth (degrees, 0 toward the
// gateway's +Z, 90 toward +X) and an elevation above the horizon.
Vec3 towardAzimuth(float azimuthDegrees, float elevationDegrees);

// World (x, z) the wind blows toward, over the waves, the clouds, the plants
// and the rain: up the courtyard. Unit length.
inline constexpr auto windHeading = Vec2 {-0.349f, 0.937f};

// Where the number keys jump to.
inline constexpr auto dawnSeconds = 9.f;
inline constexpr auto stormSeconds = 30.f;
inline constexpr auto duskSeconds = 38.5f;
inline constexpr auto nightSeconds = 46.f;
} // namespace SunkenTempleDemo
