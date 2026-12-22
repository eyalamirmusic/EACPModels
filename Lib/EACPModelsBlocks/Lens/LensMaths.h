#pragma once

#include "../Particles/ParticleMotion.h"

// The arithmetic of the Lens block, written once over the scalar type so a
// shader (GPU::Float) and the CPU (float) agree.
namespace EACPModels::Blocks::LensMaths
{
using ParticleMotion::hashBits;
using ParticleMotion::smallerOf;
using ParticleMotion::unitFrom;

inline constexpr int aberrationTaps = 6;

// The share of each channel tap `index` carries, from blue at the first to red
// at the last; each channel's shares add up to 1.
inline constexpr float aberrationTapAt(int index)
{
    return -1.f
           + 2.f * static_cast<float>(index)
                 / static_cast<float>(aberrationTaps - 1);
}

inline constexpr Vec3 unscaledAberrationWeights(int index)
{
    auto at = aberrationTapAt(index);
    return {
        at > 0.f ? at : 0.f, at > 0.f ? 1.f - at : 1.f + at, at < 0.f ? -at : 0.f};
}

inline constexpr Vec3 aberrationWeights(int index)
{
    auto total = Vec3 {};

    for (int tap = 0; tap < aberrationTaps; ++tap)
    {
        auto weights = unscaledAberrationWeights(tap);
        total.x += weights.x;
        total.y += weights.y;
        total.z += weights.z;
    }

    auto weights = unscaledAberrationWeights(index);
    return {weights.x / total.x, weights.y / total.y, weights.z / total.z};
}

// cos^4 of an angle, from its tangent squared.
template <typename Scalar>
Scalar naturalFalloff(const Scalar& tangentSquared)
{
    Scalar cosineSquared = 1.f / (1.f + tangentSquared);
    return cosineSquared * cosineSquared;
}

// What a barrel distorted image scales a pixel's distance from the centre by
// to find the scene it shows; 1 in the corners, whose distance is 1.
template <typename Scalar>
Scalar barrelScale(const Scalar& distanceSquared, const Scalar& distortion)
{
    return (1.f + distortion * distanceSquared) / (1.f + distortion);
}

// In (-1, 1), as likely above as below 0, one number per cell and frame.
template <typename Scalar, typename Bits>
Scalar grainInCell(const Bits& x, const Bits& y, const Bits& frame)
{
    Bits row = hashBits<Bits>(y * 0x85ebca6bu + hashBits<Bits>(frame + 1u));
    Bits bits = hashBits<Bits>(x * 0x9e3779b9u + row);
    return unitFrom(bits) + unitFrom(hashBits<Bits>(bits + 0x9e3779b9u)) - 1.f;
}

// How much of the grain a display luminance takes.
template <typename Scalar>
Scalar grainWeight(const Scalar& luminance)
{
    return 4.f * luminance * (1.f - luminance);
}

// The grain's largest step either way from a channel, held inside the display
// range so that clipping cannot shift the mean.
template <typename Scalar>
Scalar grainStep(const Scalar& channel, const Scalar& amount)
{
    return smallerOf(amount, smallerOf(channel, 1.f - channel));
}
} // namespace EACPModels::Blocks::LensMaths
