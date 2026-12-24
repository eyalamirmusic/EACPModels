#pragma once

#include "../Common.h"

#include <cstdint>
#include <optional>

namespace EACPModels::Blocks
{
// The plane a particle lands on instead of ParticleSettings::floor.
struct ParticleGround
{
    Vec3 point;
    // Not level: its y is above 0.
    Vec3 normal {0.f, 1.f, 0.f};

    float heightAt(const Vec3& place) const;
};

// One particle as the caller has it born, for an emitter whose settings have
// suppliedBirths: ParticleEmitter::bear. It keeps the place and the velocity
// it was born with, so what throws particles off may move as fast as it likes.
struct ParticleBirth
{
    // On the emitter's clock: 0 when it was made and at every prewarm().
    double seconds = 0.0;
    Vec3 position;
    Vec3 velocity;
    // At most the settings' lifetime, which is the longest there may be.
    float lifetime = 1.f;
    // Times the settings' size, opacity and light.
    float size = 1.f;
    float opacity = 1.f;
    float brightness = 1.f;
    // Decides what the settings leave to chance; its lowest 24 bits count.
    std::uint32_t seed = 0;
    std::optional<ParticleGround> ground {};
};

// A birth as the kernel reads it, four float4 records.
struct PackedParticleBirth
{
    // xyz, and in w the age at the end of the step it is born in.
    Vec4 place;
    // xyz and the lifetime.
    Vec4 motion;
    // x: size, y: opacity, z: the seed, w: brightness.
    Vec4 look;
    // The ground's height is x * place.x + y * place.z + z; w: 1 for ground.
    Vec4 plane;
};

PackedParticleBirth packParticleBirth(const ParticleBirth& birth,
                                      double stepEnd,
                                      float longestLifetime);
} // namespace EACPModels::Blocks
