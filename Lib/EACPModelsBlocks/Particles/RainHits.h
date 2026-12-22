#pragma once

#include "ParticleClock.h"

// Where drops land, on the CPU: the births of a splashParticles() emitter,
// worked out again from its settings. Advanced by the same seconds and
// intensity as the emitter, each hit is one of its crowns:
//
//   for (const auto& hit: hits.advance(seconds, rain.getIntensity()))
//       ripples.addDrop(hit.getCentre(), hit.radius, hit.strength);
//
// With ParticleSettings::shelter, the drops that land on something over their
// area, whose crowns stand up there, are left out.
namespace EACPModels::Blocks
{
struct RainHit
{
    // On the horizontal plane, as x and z.
    Vec2 getCentre() const { return {position.x, position.z}; }

    Vec3 position;
    float radius = 0.f;
    // From 0.4 to 1, for the drop's size.
    float strength = 0.f;
};

class RainHits
{
public:
    explicit RainHits(const ParticleSettings& splashes);

    // What the frame's time adds, in order; valid until the next call. After
    // a long frame, only hits a crown still stands on.
    const Vector<RainHit>& advance(float seconds, float intensity = 1.f);

    // As ParticleEmitter::prewarm, without returning the hits.
    void prewarm(float seconds, float intensity = 1.f);

private:
    // A hit's radius at full strength.
    static constexpr auto radius = 0.045f;

    ParticleSettings settings;
    ParticleClock clock;
    Vector<RainHit> hits;
};
} // namespace EACPModels::Blocks
