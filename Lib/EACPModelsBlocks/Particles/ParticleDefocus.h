#pragma once

#include "ParticleMotion.h"

// What a lens out of focus makes of a particle's sprite, over the scalar type
// as ParticleMotion is.
namespace EACPModels::Blocks::ParticleDefocus
{
template <typename Scalar>
struct Sprite
{
    Scalar radius;
    // What the brightness is scaled by, so the light spread over the larger
    // sprite stays the same.
    Scalar dimming;
    // 0 for the particle's own falloff, 1 for an even disc.
    Scalar discShare;
};

inline float largerOf(float a, float b)
{
    return std::max(a, b);
}

inline GPU::Float largerOf(const GPU::Float& a, float b)
{
    return GPU::max(a, b);
}

// A sprite whose light sits within `core` of its radius, seen with a circle of
// confusion of radius `blur`, in the same units. Without blur it is as it was.
template <typename Scalar>
Sprite<Scalar> defocus(const Scalar& radius, const Scalar& blur, float core)
{
    Scalar share = ParticleMotion::clampToUnit(blur / largerOf(radius, 1e-6f));
    Scalar grown = radius * (1.f - (1.f - core) * share) + blur;
    Scalar ratio = radius / largerOf(grown, 1e-6f);
    return {grown, ratio * ratio, share};
}

// The falloffs below are of `inside`, 1 minus the squared distance from the
// sprite's centre in radii, over which a disc's mean is a plain integral.
// Emissive ones are a bright core in a faint halo, lit ones one soft spot.
template <typename Scalar>
Scalar emissiveFalloff(const Scalar& inside)
{
    Scalar halo = inside * inside;
    Scalar quarter = halo * halo;
    Scalar core = quarter * quarter;
    return 0.12f * halo + 0.88f * core * halo;
}

template <typename Scalar>
Scalar litFalloff(const Scalar& inside)
{
    return inside * inside;
}

inline constexpr float emissiveMean = 0.12f / 3.f + 0.88f / 11.f;
inline constexpr float litMean = 1.f / 3.f;

// An even disc with a soft rim, holding as much light as a falloff of `mean`.
template <typename Scalar>
Scalar discFalloff(const Scalar& inside, float mean)
{
    constexpr auto rim = 2.5f;
    constexpr auto discMean = 1.f - 0.5f / rim;
    return ParticleMotion::clampToUnit(inside * rim) * (mean / discMean);
}
} // namespace EACPModels::Blocks::ParticleDefocus
