#pragma once

#include "../Common.h"

#include <cstdint>
#include <optional>

namespace EACPModels::Blocks
{
class ShelterMap;

enum class ParticleShape
{
    // A round, soft-edged dot.
    SoftDisc,
    // A hot core in a wide halo, which bloom picks up.
    Glow,
    // Drawn out along its velocity: rain, droplets.
    Streak,
    // A wisp cut from noise: mist, spray, smoke.
    Puff,
    // The crown a drop throws up, standing on its position.
    Crown,
    // A tumbling leaf, lit on both sides, which lies flat once it lands.
    Leaf
};

// Where particles are born: a box, or with `round` the disc or upright
// cylinder inside it. An emitter's areas share its rate by weight.
struct ParticleArea
{
    Vec3 centre;
    Vec3 halfExtent;
    bool round = false;
    float weight = 1.f;
};

inline constexpr auto maxParticleAreas = 8;

// Lengths are in world units (metres in the presets), y is up, colours are
// linear.
struct ParticleSettings
{
    // Fixed once an emitter is made with it. A rate that would need more
    // particles alive than this is lowered to what fits.
    int capacity = 1024;
    std::uint32_t seed = 1;

    // The first maxParticleAreas are used.
    Vector<ParticleArea> areas {ParticleArea {}};
    // Per second, at intensity 1.
    float rate = 100.f;
    // The longest a particle lives, and the share of it the shortest-lived
    // may lose.
    float lifetime = 2.f;
    float lifetimeSpread = 0.3f;

    Vec3 velocity;
    // Up to this much more or less along each axis.
    Vec3 velocitySpread;
    // Away from the vertical axis through its area's centre.
    float outwardSpeed = 0.f;

    Vec3 gravity;
    // How fast a particle takes up the motion of the air, per second; the
    // air moves by the wind and the turbulence, and without drag neither is
    // felt.
    float drag = 0.f;
    Vec3 wind;
    // A divergence-free swirl: its speed, the size of its eddies and how
    // fast they change.
    float turbulence = 0.f;
    float turbulenceScale = 2.f;
    float turbulenceRate = 0.3f;

    // Particles come to rest at this height rather than fall through it.
    std::optional<float> floor;
    // The share of their falling speed they keep when they land, going up.
    float bounce = 0.f;

    // Fixed once an emitter is made with it: particles are born only as
    // ParticleEmitter::bear is told, and the areas, the rate, the velocity and
    // its spread, the outward speed and the lifetime's spread have no say.
    bool suppliedBirths = false;

    ParticleShape shape = ParticleShape::SoftDisc;
    // The radius (a streak's half width) at birth and at death, and how much
    // more or less of it each particle may have.
    float sizeAtBirth = 0.05f;
    float sizeAtDeath = 0.05f;
    float sizeVariation = 0.3f;
    // How long a streak is, as the time its particle takes to cross it.
    float streakSeconds = 0.03f;
    // How tall a disc, a glow or a puff is for its width.
    float heightScale = 1.f;
    // Radians per second, for puffs and leaves.
    float spin = 0.f;
    // How far noise eats into a puff's outline, from 0, a soft round one, to
    // 1, a shred unlike any other: for smoke whose puffs should not be told
    // apart.
    float raggedness = 0.f;
    // Draws a disc, a glow or a puff out along its velocity, by the way it
    // goes in this time and at most to four times its size.
    float stretchSeconds = 0.f;

    // The colour and, in w, the opacity.
    Vec4 colourAtBirth {1.f, 1.f, 1.f, 1.f};
    Vec4 colourAtDeath {1.f, 1.f, 1.f, 1.f};
    // 1 goes from one colour to the other over life, 0 gives each particle
    // its own colour between them.
    float colourOverLife = 1.f;
    float brightnessVariation = 0.f;
    // The shares of its life a particle fades in and out over.
    float fadeIn = 0.1f;
    float fadeOut = 0.3f;

    // The colour's own light, and how much of the scene's it reflects.
    float emission = 0.f;
    float lighting = 1.f;
    // Toward 1 the particle is bright against the light (mist and drops do
    // that), at 0 the same from everywhere.
    float forwardScattering = 0.f;
    // The share of the sun's light ParticleSystemView::sunShadow keeps off it,
    // looked up at a particle's four corners. Less than 1 suits smoke, which
    // passes on light from its sunny parts.
    float shadowing = 0.f;
    // 1 adds its colour to what is behind it, 0 covers it by its opacity.
    float additive = 0.f;

    // Flashes per second, and the share of the light that goes out between
    // them.
    float blinkRate = 0.f;
    float blinkDepth = 1.f;

    // Fades where geometry is nearer than this behind the particle, and
    // where the camera is nearer than nearFade.
    float softDistance = 0.1f;
    float nearFade = 0.3f;

    // The first area is centred on the camera, offset by its own centre, and
    // particles that leave it come back in at the other side.
    bool followsCamera = false;

    // Rain stays out of what this covers: crowns stand on top of whatever is
    // over the place they would have been, and other shapes are not drawn
    // where they are under it. The caller's, and it must outlive the emitter
    // and any RainHits made with the settings.
    const ShelterMap* shelter = nullptr;
};

// The rate an emitter runs at: `rate`, or less where the capacity is short.
float particleRateWithin(const ParticleSettings& settings);

// The same effect with a share of the particles, and of the memory.
ParticleSettings withParticleDensity(ParticleSettings settings, float density);

// Densities to pass it: a desktop, a laptop, and a phone or a web page.
enum class ParticleQuality
{
    High,
    Medium,
    Low
};

float particleDensityFor(ParticleQuality quality);
} // namespace EACPModels::Blocks
