#pragma once

#include "../Common.h"

#include <EACPModels/Scene/PunctualLights.h>

#include <cstdint>

namespace EACPModels::Blocks
{
// How a particle gets its light: Emissive ones glow by themselves (fireflies,
// sparks), Lit ones scatter the scene's (dust, pollen).
enum class ParticleStyle
{
    Emissive,
    Lit
};

inline constexpr int maxParticlesPerField = 65536;

// One population of particles in a box. Nothing is simulated: each one's
// place, size and brightness is a function of its index and the time.
struct ParticleField
{
    ParticleStyle style = ParticleStyle::Emissive;

    // The box they stay inside, in world units. They fade out toward its
    // faces, so it shows no edge.
    Vec3 centre;
    Vec3 halfExtents {1.f, 1.f, 1.f};

    // Up to maxParticlesPerField.
    int count = 256;

    // A sprite's diameter in world units, most of them near the smaller. An
    // Emissive one's bright core is about a third of it, the rest its halo.
    float minSize = 0.02f;
    float maxSize = 0.05f;

    // Linear. Emissive: the radiance at the sprite's centre is colour *
    // intensity, above 1 for bloom to pick up. Lit: the share of the light
    // it scatters.
    Vec3 colour {1.f, 1.f, 1.f};
    float intensity = 1.f;

    // World units per second; what drifts out of one face comes in at the
    // opposite one.
    Vec3 drift;

    // How far each one wanders from its path along each axis, and how many
    // turns of the wander it makes a second.
    float wanderAmplitude = 0.f;
    float wanderSpeed = 0.1f;

    // Pulses per second, each particle at its own pace, and how much of the
    // light goes between pulses: 0 is steady, 1 goes dark.
    float flickerRate = 0.f;
    float flickerDepth = 0.f;

    // Seconds until one fades out and another fades in elsewhere, varied per
    // particle; 0 for never.
    float lifetime = 12.f;

    // They fade over this distance before the surface behind them, where the
    // scene's depth can be read, and over the last of these units in front
    // of the camera.
    float softDistance = 0.1f;
    float nearFadeDistance = 0.4f;

    // Lit ones': the phase function's anisotropy, 0 even, toward 1 brightest
    // looking into the light.
    float anisotropy = 0.5f;

    std::uint32_t seed = 1;
};

struct ParticleState
{
    Vec3 position;
    float radius = 0.f;
    // 0 to 1, times the field's colour and intensity.
    float brightness = 0.f;
};

// Particle `index` at a time: the same function the vertex shader runs.
ParticleState getParticleAt(const ParticleField& field, int index, float seconds);

// How many are drawn: none for an empty box or size, at most
// maxParticlesPerField.
int getParticleCount(const ParticleField& field);

// Everywhere the field's particles reach, their sprites included.
Bounds getParticleBounds(const ParticleField& field);

// A field's numbers as the vertex shader reads them.
struct PackedParticleField
{
    // xyz: the box's centre, w: the time.
    Vec4 centre;
    // xyz: how far paths run from the centre, w: the wander's turns a second.
    Vec4 reach;
    // xyz: box lengths drifted a second, w: lives a second.
    Vec4 drift;
    // xyz: the wander's amplitude, w: 1 to fade lives in and out.
    Vec4 wander;
    // x, y: the smallest and largest radius, z: pulses a second, w: how much
    // light goes between them.
    Vec4 shape;
    // xyz: colour times intensity, w: the phase function's anisotropy.
    Vec4 colour;
    // x: 1 over the soft distance, y: 1 over the near fade's.
    Vec4 fades;
    std::uint32_t seed = 0;
};

PackedParticleField packParticleField(const ParticleField& field, float seconds);

inline constexpr int maxParticleLights = 8;

// The point, spot and rect lights that reach the field most brightly, up to
// maxParticleLights, as indices into lights; rect lights count as points on
// the side they face.
Vector<int> pickParticleLights(Span<const PunctualLight> lights,
                               const ParticleField& field);
} // namespace EACPModels::Blocks
