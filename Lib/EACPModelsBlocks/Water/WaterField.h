#pragma once

#include "../Common.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// The ripples on still water and the light they focus below, as a pure
// function of the water's numbers. Written once over the scalar type and a
// type holding several waves side by side, so the shaders (GPU::Float,
// GPU::Float4) and the CPU (float, float) find the same surface.
namespace EACPModels::Blocks::WaterField
{
inline constexpr auto waveCount = 8;
inline constexpr auto ringCount = 8;

inline constexpr float waveDirectionX[waveCount] = {
    0.955f, -0.416f, -0.821f, 0.673f, 0.454f, -0.971f, -0.062f, 1.f};
inline constexpr float waveDirectionZ[waveCount] = {
    0.296f, 0.909f, -0.572f, -0.740f, 0.891f, 0.239f, -0.998f, 0.f};

// Each wave is shorter than the last by a factor, and lower by its power.
inline constexpr auto wavelengthRatio = 0.83f;
inline constexpr auto steepnessPower = 1.4f;

inline constexpr auto crestsPerDrop = 3.f;

// How far a focused ray's landing is spread, which keeps folds of the
// surface from focusing to infinity.
inline constexpr auto focusSoftness = 0.15f;

template <typename Wide>
struct Lanes;

template <>
struct Lanes<float>
{
    static constexpr auto width = 1;

    static float each(const float* factors, float value)
    {
        return factors[0] * value;
    }

    static float sum(float value) { return value; }
};

template <>
struct Lanes<GPU::Float4>
{
    static constexpr auto width = 4;

    static GPU::Float4 each(const float* factors, const GPU::Float& value)
    {
        return GPU::float4(value * factors[0],
                           value * factors[1],
                           value * factors[2],
                           value * factors[3]);
    }

    static GPU::Float sum(const GPU::Float4& value)
    {
        return value.x() + value.y() + value.z() + value.w();
    }
};

inline float largerOf(float a, float b)
{
    return std::max(a, b);
}

inline GPU::Float4 largerOf(const GPU::Float4& a, const GPU::Float4& b)
{
    return GPU::max(a, b);
}

inline float atLeast(float value, float least)
{
    return std::max(value, least);
}

inline GPU::Float atLeast(const GPU::Float& value, float least)
{
    return GPU::max(value, least);
}

inline float clampToUnit(float value)
{
    return std::clamp(value, 0.f, 1.f);
}

template <GPU::ShaderValueLike Value>
Value clampToUnit(const Value& value)
{
    return GPU::clamp(value, 0.f, 1.f);
}

// Phases are in radians and already hold the time.
template <typename Scalar, typename Wide>
struct Inputs
{
    static constexpr auto waveLanes = waveCount / Lanes<Wide>::width;
    static constexpr auto ringLanes = ringCount / Lanes<Wide>::width;

    Scalar waveNumber;
    Scalar waveHeight;
    Scalar warpPhaseX;
    Scalar warpPhaseZ;
    Array<Wide, waveLanes> wavePhases;

    Array<Wide, ringLanes> ringX;
    Array<Wide, ringLanes> ringZ;
    Array<Wide, ringLanes> ringHeights;
    Array<Wide, ringLanes> ringPhases;
    Array<Wide, ringLanes> ringWaveNumbers;
    Array<Wide, ringLanes> ringFades;
};

// How far the point moves in x and z over one pixel across and one down, so
// waves too fine to draw fade out; all zero to keep every wave.
template <typename Scalar>
struct Footprint
{
    Scalar acrossX;
    Scalar acrossZ;
    Scalar downX;
    Scalar downZ;
};

// The height in world units, its slope along x and z, and how the slope
// changes along them.
template <typename Scalar>
struct Sample
{
    Scalar height;
    Scalar slopeX;
    Scalar slopeZ;
    Scalar curveXX;
    Scalar curveXZ;
    Scalar curveZZ;
};

template <typename Scalar>
Sample<Scalar> operator+(const Sample<Scalar>& a, const Sample<Scalar>& b)
{
    return {a.height + b.height,
            a.slopeX + b.slopeX,
            a.slopeZ + b.slopeZ,
            a.curveXX + b.curveXX,
            a.curveXZ + b.curveXZ,
            a.curveZZ + b.curveZZ};
}

template <typename Scalar, typename Wide>
Sample<Scalar> summed(const Sample<Wide>& lanes)
{
    return {Lanes<Wide>::sum(lanes.height),
            Lanes<Wide>::sum(lanes.slopeX),
            Lanes<Wide>::sum(lanes.slopeZ),
            Lanes<Wide>::sum(lanes.curveXX),
            Lanes<Wide>::sum(lanes.curveXZ),
            Lanes<Wide>::sum(lanes.curveZZ)};
}

// 1 for a wave several pixels long, 0 from two pixels down.
template <typename Scalar, typename Wide>
Wide drawnShare(const Wide& waveX, const Wide& waveZ, const Footprint<Scalar>& pixel)
{
    using std::abs;

    Wide across = abs(waveX * pixel.acrossX + waveZ * pixel.acrossZ);
    Wide down = abs(waveX * pixel.downX + waveZ * pixel.downZ);
    return clampToUnit(Wide {2.f - 0.65f * largerOf(across, down)});
}

// The waves are laid out on a gently warped plane, which breaks up the
// lattice a few straight ones make.
template <typename Scalar, typename Wide>
Sample<Scalar> waves(const Inputs<Scalar, Wide>& water,
                     const Scalar& x,
                     const Scalar& z,
                     const Footprint<Scalar>& pixel)
{
    using std::cos;
    using std::sin;

    constexpr auto warpFrequency = 1.f / 4.3f;
    constexpr auto warpReach = 0.42f;

    Scalar warpNumber = water.waveNumber * warpFrequency;
    Scalar warp = warpReach / warpNumber;
    Scalar slowX = warpNumber * z + water.warpPhaseX;
    Scalar quickX = 2.3f * warpNumber * z + 1.f;
    Scalar slowZ = 1.13f * warpNumber * x - water.warpPhaseZ;
    Scalar quickZ = 2.1f * warpNumber * x + 4.f;
    Scalar warpedX = x + warp * (sin(slowX) + 0.4f * sin(quickX));
    Scalar warpedZ = z + warp * (sin(slowZ) + 0.4f * sin(quickZ));
    Scalar xAlongZ = warpReach * (cos(slowX) + 0.92f * cos(quickX));
    Scalar zAlongX = warpReach * (1.13f * cos(slowZ) + 0.84f * cos(quickZ));

    float scalesX[waveCount];
    float scalesZ[waveCount];
    float heights[waveCount];

    for (int i = 0; i < waveCount; ++i)
    {
        auto length = std::pow(wavelengthRatio, static_cast<float>(i));
        scalesX[i] = waveDirectionX[i] / length;
        scalesZ[i] = waveDirectionZ[i] / length;
        heights[i] = std::pow(length, steepnessPower);
    }

    auto total =
        Sample<Scalar> {x * 0.f, x * 0.f, x * 0.f, x * 0.f, x * 0.f, x * 0.f};

    for (int lane = 0; lane < Inputs<Scalar, Wide>::waveLanes; ++lane)
    {
        auto first = lane * Lanes<Wide>::width;
        Wide alongX = Lanes<Wide>::each(scalesX + first, water.waveNumber);
        Wide alongZ = Lanes<Wide>::each(scalesZ + first, water.waveNumber);
        Wide height = Lanes<Wide>::each(heights + first, water.waveHeight)
                      * drawnShare(alongX, alongZ, pixel);
        Wide phase = alongX * warpedX + alongZ * warpedZ - water.wavePhases[lane];
        Wide rise = height * sin(phase);
        Wide lean = height * cos(phase);

        total = total
                + summed<Scalar>(Sample<Wide> {rise,
                                               lean * alongX,
                                               lean * alongZ,
                                               -rise * alongX * alongX,
                                               -rise * alongX * alongZ,
                                               -rise * alongZ * alongZ});
    }

    Scalar curveXX = total.curveXX + 2.f * total.curveXZ * zAlongX
                     + total.curveZZ * zAlongX * zAlongX;
    Scalar curveZZ = total.curveXX * xAlongZ * xAlongZ
                     + 2.f * total.curveXZ * xAlongZ + total.curveZZ;
    Scalar curveXZ = total.curveXX * xAlongZ
                     + total.curveXZ * (1.f + xAlongZ * zAlongX)
                     + total.curveZZ * zAlongX;

    return {total.height,
            total.slopeX + total.slopeZ * zAlongX,
            total.slopeX * xAlongZ + total.slopeZ,
            curveXX,
            curveXZ,
            curveZZ};
}

// A drop's packet of crests leaves each source once a period and dies away
// with distance; the fading itself is left out of the slope, being slow.
template <typename Scalar, typename Wide>
Sample<Scalar> rings(const Inputs<Scalar, Wide>& water,
                     const Scalar& x,
                     const Scalar& z,
                     const Footprint<Scalar>& pixel)
{
    using std::cos;
    using std::exp;
    using std::sin;
    using std::sqrt;

    auto total =
        Sample<Scalar> {x * 0.f, x * 0.f, x * 0.f, x * 0.f, x * 0.f, x * 0.f};

    for (int lane = 0; lane < Inputs<Scalar, Wide>::ringLanes; ++lane)
    {
        Wide number = water.ringWaveNumbers[lane];
        Wide offsetX = x - water.ringX[lane];
        Wide offsetZ = z - water.ringZ[lane];
        Wide squared = offsetX * offsetX + offsetZ * offsetZ;
        Wide distance = sqrt(squared + 1e-8f);
        Wide outX = offsetX / distance;
        Wide outZ = offsetZ / distance;

        Wide crestNumber = number * crestsPerDrop;
        Wide grown = squared / (squared + 0.25f / (number * number));
        Wide height = water.ringHeights[lane] * grown
                      * exp(-distance * water.ringFades[lane])
                      * drawnShare(crestNumber * outX, crestNumber * outZ, pixel);

        Wide phase = water.ringPhases[lane] - number * distance;
        Wide sine = sin(phase);
        Wide envelope = 0.5f + 0.5f * cos(phase);
        Wide crest = sin(phase * crestsPerDrop);
        Wide crestLean = cos(phase * crestsPerDrop);

        Wide rise = envelope * envelope * crest;
        Wide lean = envelope * (crestsPerDrop * envelope * crestLean - sine * crest);
        Wide bend = envelope
                        * (-(crestsPerDrop * crestsPerDrop) * envelope * crest
                           - 2.f * crestsPerDrop * sine * crestLean
                           - (2.f * envelope - 1.f) * crest)
                    + 0.5f * sine * sine * crest;

        Wide slope = -height * number * lean;
        Wide curve = height * number * number * bend;
        Wide around = slope / distance;

        total = total
                + summed<Scalar>(
                    Sample<Wide> {height * rise,
                                  slope * outX,
                                  slope * outZ,
                                  curve * outX * outX + around * outZ * outZ,
                                  (curve - around) * outX * outZ,
                                  curve * outZ * outZ + around * outX * outX});
    }

    return total;
}

template <typename Scalar, typename Wide>
Sample<Scalar> surface(const Inputs<Scalar, Wide>& water,
                       const Scalar& x,
                       const Scalar& z,
                       const Footprint<Scalar>& pixel)
{
    return waves(water, x, z, pixel) + rings(water, x, z, pixel);
}

// The light arriving at a point below over what flat water would send it,
// given where its ray came through flat water and how far a slope of 1 there
// throws the ray: one over the area a small patch of the surface spreads to.
// Its mean over the floor is close to 1.
template <typename Scalar, typename Wide>
Scalar focusedLight(const Inputs<Scalar, Wide>& water,
                    const Scalar& entryX,
                    const Scalar& entryZ,
                    const Scalar& reach,
                    const Footprint<Scalar>& pixel)
{
    using std::sqrt;

    auto above = surface(water, entryX, entryZ, pixel);
    Scalar x = entryX - reach * above.slopeX;
    Scalar z = entryZ - reach * above.slopeZ;
    auto there = surface(water, x, z, pixel);

    Scalar shear = reach * there.curveXZ;
    Scalar spread = (1.f + reach * there.curveXX) * (1.f + reach * there.curveZZ)
                    - shear * shear;
    constexpr auto softened = focusSoftness * focusSoftness;
    return sqrt((1.f + softened) / (spread * spread + softened));
}
} // namespace EACPModels::Blocks::WaterField
