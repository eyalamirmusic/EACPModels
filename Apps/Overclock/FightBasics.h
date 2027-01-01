#pragma once

#include "Fighter.h"

#include <algorithm>
#include <cmath>

namespace OverclockDemo
{
inline constexpr auto vesper = 0;
inline constexpr auto warden = 1;
inline constexpr auto wardenCount = 6;
inline constexpr auto fighterCount = 1 + wardenCount;

// One of the characters of a model that holds several.
struct CharacterStart
{
    int firstNode = 0;
    std::string_view rigName;
};

inline constexpr auto pavementHeight = 0.11f;

// The guard's feet belong to the footwork; a move's own feet are added to it.
inline constexpr auto leftHome = Vec3 {0.02f, 0.f, 0.36f};
inline constexpr auto rightHome = Vec3 {-0.1f, 0.f, -0.38f};
inline constexpr auto ankleAside = 0.13f;

// Off the ground, with the feet left to the stance.
struct Flight
{
    int fighter = vesper;
    double from = 0.0;
    double to = 0.0;
    double rising = 0.35;
};

inline float smoothly(double from, double to, double time)
{
    auto into =
        static_cast<float>(std::clamp((time - from) / (to - from), 0.0, 1.0));
    return into * into * (3.f - 2.f * into);
}

inline float groundAt(const Vec3& place)
{
    constexpr auto kerb = 5.f;
    constexpr auto level = 1.12f;
    constexpr auto camber = -0.0055f;

    auto away = std::abs(place.x);

    if (away > kerb)
        return pavementHeight;

    return camber * std::max(away - level, 0.f);
}

// On the ground at the footing, however high the footing itself is.
inline Placement placementOn(const Footing& footing, float scale)
{
    const auto& place = footing.position;
    return {.position = {place.x, groundAt(place), place.z},
            .heading = footing.heading,
            .scale = scale};
}

inline Stance onGuard()
{
    auto stance = guardStance();
    stance.leftFoot.place = {};
    stance.rightFoot.place = {};
    return stance;
}

template <typename Change>
Stance changed(const Change& change)
{
    auto stance = onGuard();
    change(stance);
    return stance;
}

// A foot's place in the space of a body on guard, and of one that walks, which
// has its feet under the hips.
inline Vec3 footHome(Side side)
{
    return side == Left ? leftHome + Vec3 {ankleAside, 0.f, 0.f}
                        : rightHome - Vec3 {ankleAside, 0.f, 0.f};
}

inline Vec3 fromHomeToStride(Side side)
{
    constexpr auto underTheHips = 0.07f;
    return Vec3 {side == Left ? underTheHips : -underTheHips, 0.f, 0.f}
           - footHome(side);
}
} // namespace OverclockDemo
