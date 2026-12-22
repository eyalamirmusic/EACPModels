#pragma once

#include "../Common.h"

#include <algorithm>

// What the atmosphere's CPU evaluation and its shader both say, so the two
// stay one model.
namespace EACPModels::Blocks::AtmosphereMaths
{
// The cloud layer is a plane overhead bent down at the horizon by this much.
inline constexpr auto cloudBend = 0.14f;
inline constexpr auto cloudFrequency = 0.19f;
inline constexpr auto cloudWarpFrequency = 0.43f;
inline constexpr auto cloudWarp = 0.07f;
inline constexpr auto cloudDetailFrequency = 3.7f;
inline constexpr auto cloudDetailShare = 0.30f;
inline constexpr auto cloudEdge = 0.38f;
inline constexpr auto cloudReliefStep = 0.022f;
inline constexpr auto cloudReliefGain = 2.6f;
inline constexpr auto cloudLiningAnisotropy = 0.72f;
inline constexpr auto cloudHorizonFade = 0.24f;
// How much of its own colour the air under a storm keeps.
inline constexpr auto horizonColourKept = 0.3f;

inline float smoothBetween(float edge0, float edge1, float value)
{
    auto t = std::clamp((value - edge0) / (edge1 - edge0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline Vec3 grey(float value)
{
    return {value, value, value};
}

inline float luminanceOf(const Vec3& colour)
{
    return colour.x * 0.2126f + colour.y * 0.7152f + colour.z * 0.0722f;
}
} // namespace EACPModels::Blocks::AtmosphereMaths
