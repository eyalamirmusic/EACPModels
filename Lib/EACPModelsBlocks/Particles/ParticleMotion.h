#pragma once

#include "../Common.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

// Where a particle is and how bright, as a pure function of its index, its
// field's numbers and the time. Written once over the scalar type, so the
// vertex shader (GPU::Float) and the CPU (float) move the same particles.
namespace EACPModels::Blocks::ParticleMotion
{
inline float unitFrom(std::uint32_t bits)
{
    return static_cast<float>(bits >> 8u) * (1.f / 16777216.f);
}

inline GPU::Float unitFrom(const GPU::UInt& bits)
{
    return GPU::toFloat(bits >> 8u) * (1.f / 16777216.f);
}

inline std::uint32_t cycleBits(float cycle)
{
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(cycle));
}

inline GPU::UInt cycleBits(const GPU::Float& cycle)
{
    return GPU::toUInt(GPU::toInt(cycle));
}

inline float smallerOf(float a, float b)
{
    return std::min(a, b);
}

inline GPU::Float smallerOf(const GPU::Float& a, const GPU::Float& b)
{
    return GPU::min(a, b);
}

inline float clampToUnit(float value)
{
    return std::clamp(value, 0.f, 1.f);
}

inline GPU::Float clampToUnit(const GPU::Float& value)
{
    return GPU::clamp(value, 0.f, 1.f);
}

template <typename Bits>
Bits hashBits(const Bits& value)
{
    Bits mixed = (value ^ (value >> 16u)) * 0x45d9f3bu;
    mixed = (mixed ^ (mixed >> 16u)) * 0x45d9f3bu;
    return mixed ^ (mixed >> 16u);
}

// In [0, 1), a different number per channel of a key.
template <typename Bits>
auto randomUnit(const Bits& key, std::uint32_t channel)
{
    return unitFrom(hashBits<Bits>(key + (channel + 1u) * 0x9e3779b9u));
}

template <typename Scalar>
Scalar fractionOf(const Scalar& value)
{
    using std::floor;
    return value - floor(value);
}

template <typename Scalar>
Scalar smoothRamp(const Scalar& value)
{
    Scalar t = clampToUnit(value);
    return t * t * (3.f - 2.f * t);
}

// 0 at either end of [0, 1], rising to 1 within `band` of them.
template <typename Scalar>
Scalar fadeAtEnds(const Scalar& unit, float band)
{
    return smoothRamp<Scalar>(smallerOf(unit, 1.f - unit) * (1.f / band));
}

template <typename Scalar>
Scalar sineOfTurns(const Scalar& turns)
{
    using std::sin;
    return sin(fractionOf<Scalar>(turns) * 6.2831853f);
}

template <typename Scalar>
struct AxisInputs
{
    Scalar centre;
    // How far from the centre a particle's path runs, leaving room for the
    // wander inside the box.
    Scalar reach;
    // Box lengths drifted per second.
    Scalar drift;
    Scalar wander;
};

template <typename Scalar, typename Bits>
struct FieldInputs
{
    AxisInputs<Scalar> x;
    AxisInputs<Scalar> y;
    AxisInputs<Scalar> z;
    Scalar time;
    Scalar wanderSpeed;
    Scalar minRadius;
    Scalar maxRadius;
    Scalar flickerRate;
    Scalar flickerDepth;
    // Lives per second, 0 for particles that never respawn.
    Scalar lifeRate;
    // 1 to fade each life in and out.
    Scalar fadesLife;
    Bits seed;
};

template <typename Scalar>
struct State
{
    Scalar x;
    Scalar y;
    Scalar z;
    Scalar radius;
    Scalar brightness;
};

template <typename Scalar>
struct AxisState
{
    Scalar position;
    Scalar fade;
};

inline constexpr auto edgeFadeBand = 0.08f;
inline constexpr auto lifeFadeBand = 0.2f;

template <typename Scalar, typename Bits>
AxisState<Scalar> moveAlongAxis(const AxisInputs<Scalar>& axis,
                                const FieldInputs<Scalar, Bits>& field,
                                const Bits& spawn,
                                std::uint32_t firstChannel)
{
    auto random = [&](std::uint32_t channel)
    { return randomUnit(spawn, firstChannel + channel); };

    Scalar pace = 0.7f + 0.6f * random(1u);
    Scalar along = fractionOf<Scalar>(random(0u) + field.time * axis.drift * pace);
    Scalar turns = field.time * field.wanderSpeed;
    Scalar slow =
        sineOfTurns<Scalar>(random(2u) + turns * (0.6f + 0.8f * random(3u)));
    Scalar quick =
        sineOfTurns<Scalar>(random(4u) + turns * (1.7f + 1.2f * random(5u)));
    Scalar wandered = axis.wander * (slow * 0.7f + quick * 0.3f);

    return {axis.centre + (along * 2.f - 1.f) * axis.reach + wandered,
            fadeAtEnds<Scalar>(along, edgeFadeBand)};
}

template <typename Scalar, typename Bits>
State<Scalar> evaluate(const FieldInputs<Scalar, Bits>& field, const Bits& index)
{
    using std::floor;

    Bits key = hashBits<Bits>(index + field.seed);
    Scalar lives = field.time * field.lifeRate * (0.75f + 0.5f * randomUnit(key, 0u))
                   + randomUnit(key, 1u);
    Scalar cycle = floor(lives);
    Scalar age = lives - cycle;
    Bits spawn = hashBits<Bits>(key ^ (cycleBits(cycle) * 0x9e3779b1u));

    auto x = moveAlongAxis(field.x, field, spawn, 0u);
    auto y = moveAlongAxis(field.y, field, spawn, 6u);
    auto z = moveAlongAxis(field.z, field, spawn, 12u);

    Scalar sizePick = randomUnit(key, 2u);
    Scalar radius =
        field.minRadius + (field.maxRadius - field.minRadius) * sizePick * sizePick;

    Scalar pulseTurns =
        field.time * field.flickerRate * (0.7f + 0.6f * randomUnit(key, 3u))
        + randomUnit(key, 4u);
    Scalar wave = 0.5f + 0.5f * sineOfTurns<Scalar>(pulseTurns);
    Scalar pulse = 1.f - field.flickerDepth * (1.f - wave * wave);
    Scalar lifeFade =
        1.f - field.fadesLife * (1.f - fadeAtEnds<Scalar>(age, lifeFadeBand));
    Scalar own = 0.5f + 0.5f * randomUnit(key, 5u);

    return {x.position,
            y.position,
            z.position,
            radius,
            own * pulse * lifeFade * x.fade * y.fade * z.fade};
}
} // namespace EACPModels::Blocks::ParticleMotion
