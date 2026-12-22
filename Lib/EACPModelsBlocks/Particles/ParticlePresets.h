#pragma once

#include "ParticleSettings.h"

// Settings for ParticleSystem::add, in metres, to use as they are or change.
// withParticleDensity() thins any of them for a slower device.
namespace EACPModels::Blocks
{
struct RainOptions
{
    // Its horizontal part slants the rain.
    Vec3 wind {};
    // Half the box of rain around the camera.
    Vec3 halfExtent {9.5f, 6.f, 9.5f};
    // At intensity 1.
    int streaks = 20000;
};

// Streaks in a box that follows the camera; setIntensity() is how hard it
// rains.
ParticleSettings rainParticles(const RainOptions& options = {});

// The crowns drops throw up where they land. Each surface is an area with no
// height, and shares the drops by its size: a pool, a floor, a step. Give the
// same settings to RainHits for the points.
ParticleSettings splashParticles(const Vector<ParticleArea>& surfaces,
                                 float dropsPerSquareMetre = 14.f);

// Faint, slow puffs lying over an area, such as a pool's surface.
ParticleSettings mistParticles(const ParticleArea& area, const Vec3& wind = {});

// Wandering lights that flash on their own time. Their cores are far above 1,
// for bloom to pick up.
ParticleSettings fireflyParticles(const ParticleArea& area, int count = 60);

// Leaves that sway down from an area, and lie a while on the floor.
ParticleSettings leafParticles(const ParticleArea& canopy,
                               float floor,
                               int count = 80,
                               const Vec3& wind = {});

// Sparks rising from fires, each area being a brazier's coals.
ParticleSettings emberParticles(const Vector<ParticleArea>& coals,
                                float sparksPerSecond = 45.f);

// What a waterfall throws up along its foot: the cloud, and the droplets
// that leap out of it and fall back to the foot's height.
ParticleSettings waterfallMistParticles(const ParticleArea& foot);
ParticleSettings waterfallDropletParticles(const ParticleArea& foot);
} // namespace EACPModels::Blocks
