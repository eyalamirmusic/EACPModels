#pragma once

#include "ParticleSettings.h"

// A particle's own random numbers: the same from the serial and the seed in a
// kernel, in a vertex shader and on the CPU, so none is stored.
namespace EACPModels::Blocks
{
enum class ParticleDraw : unsigned
{
    Area,
    PlaceX,
    PlaceY,
    PlaceZ,
    VelocityX,
    VelocityY,
    VelocityZ,
    Lifetime,
    Size,
    Colour,
    Brightness,
    Angle,
    Turn,
    Blink
};

// UInt or std::uint32_t.
template <typename Unsigned>
Unsigned scrambleParticleBits(const Unsigned& value)
{
    auto mixed = (value ^ (value >> 16u)) * 0x7feb352du;
    mixed = (mixed ^ (mixed >> 15u)) * 0x846ca68bu;
    return mixed ^ (mixed >> 16u);
}

template <typename Unsigned>
Unsigned
    particleBits(const Unsigned& serial, const Unsigned& seed, ParticleDraw draw)
{
    auto drawn = (static_cast<unsigned>(draw) + 1u) * 0xc2b2ae35u;
    return scrambleParticleBits(Unsigned {
        scrambleParticleBits(Unsigned {serial + seed * 0x9e3779b9u}) + drawn});
}

inline constexpr auto particleBitsToUnit = 1.f / 16777216.f;

// In [0, 1).
inline GPU::Float
    particleRandom(const GPU::UInt& serial, const GPU::UInt& seed, ParticleDraw draw)
{
    return GPU::toFloat(particleBits(serial, seed, draw) >> 8u) * particleBitsToUnit;
}

inline float
    particleRandom(std::uint32_t serial, std::uint32_t seed, ParticleDraw draw)
{
    return static_cast<float>(particleBits(serial, seed, draw) >> 8u)
           * particleBitsToUnit;
}

// Where in its areas a particle is due, whatever stands over the place.
Vec3 particlePlaceInArea(const ParticleSettings& settings, std::uint32_t serial);

// Where the emitter bears a particle, as its kernel works it out: a crown on
// top of the shelter over its place in the area.
Vec3 particleBirthPlace(const ParticleSettings& settings, std::uint32_t serial);
} // namespace EACPModels::Blocks
