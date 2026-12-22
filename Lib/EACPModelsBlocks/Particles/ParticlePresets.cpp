#include "ParticlePresets.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
float footprintOf(const ParticleArea& area)
{
    auto rectangle = 4.f * area.halfExtent.x * area.halfExtent.z;
    return area.round ? rectangle * 0.7854f : rectangle;
}

// Enough room for the rate, and a rate that keeps `count` alive on average.
void keepAlive(ParticleSettings& settings, float count)
{
    auto averageLife = settings.lifetime * (1.f - settings.lifetimeSpread * 0.5f);
    settings.rate = count / averageLife;
    settings.capacity =
        static_cast<int>(std::ceil(settings.rate * (settings.lifetime + 0.1f))) + 1;
}

void keepRate(ParticleSettings& settings, float rate)
{
    keepAlive(settings,
              rate * settings.lifetime * (1.f - settings.lifetimeSpread * 0.5f));
}
} // namespace

ParticleSettings rainParticles(const RainOptions& options)
{
    auto settings = ParticleSettings {};
    settings.areas = {ParticleArea {{}, options.halfExtent}};
    settings.followsCamera = true;
    settings.lifetime = 1.f;
    settings.lifetimeSpread = 0.3f;
    keepAlive(settings, static_cast<float>(options.streaks));

    settings.velocity = {options.wind.x, -8.6f, options.wind.z};
    settings.velocitySpread = {0.35f, 1.1f, 0.35f};

    settings.shape = ParticleShape::Streak;
    settings.sizeAtBirth = 0.0016f;
    settings.sizeAtDeath = 0.0016f;
    settings.sizeVariation = 0.4f;
    settings.streakSeconds = 0.036f;
    settings.colourAtBirth = {0.78f, 0.85f, 0.94f, 0.5f};
    settings.colourAtDeath = settings.colourAtBirth;
    settings.brightnessVariation = 0.4f;
    settings.fadeIn = 0.12f;
    settings.fadeOut = 0.12f;
    settings.forwardScattering = 0.55f;
    settings.softDistance = 0.1f;
    settings.nearFade = 1.1f;
    return settings;
}

ParticleSettings splashParticles(const Vector<ParticleArea>& surfaces,
                                 float dropsPerSquareMetre)
{
    auto settings = ParticleSettings {};
    settings.areas = surfaces;
    auto footprint = 0.f;

    for (auto& area: settings.areas)
    {
        area.weight = footprintOf(area);
        footprint += area.weight;
    }

    settings.lifetime = 0.3f;
    settings.lifetimeSpread = 0.35f;
    keepRate(settings, dropsPerSquareMetre * footprint);

    settings.shape = ParticleShape::Crown;
    settings.sizeAtBirth = 0.035f;
    settings.sizeAtDeath = 0.06f;
    settings.sizeVariation = 0.45f;
    settings.colourAtBirth = {0.78f, 0.86f, 0.94f, 0.55f};
    settings.colourAtDeath = {0.78f, 0.86f, 0.94f, 0.35f};
    settings.brightnessVariation = 0.2f;
    settings.fadeIn = 0.05f;
    settings.fadeOut = 0.4f;
    settings.forwardScattering = 0.4f;
    settings.softDistance = 0.01f;
    return settings;
}

ParticleSettings mistParticles(const ParticleArea& area, const Vec3& wind)
{
    auto settings = ParticleSettings {};
    settings.areas = {area};
    settings.lifetime = 14.f;
    settings.lifetimeSpread = 0.4f;
    keepAlive(settings, std::clamp(footprintOf(area) * 0.75f, 12.f, 220.f));

    settings.velocitySpread = {0.12f, 0.02f, 0.12f};
    settings.drag = 0.5f;
    settings.wind = wind;
    settings.turbulence = 0.1f;
    settings.turbulenceScale = 6.f;
    settings.turbulenceRate = 0.1f;

    settings.shape = ParticleShape::Puff;
    settings.sizeAtBirth = 1.4f;
    settings.sizeAtDeath = 2.6f;
    settings.sizeVariation = 0.4f;
    settings.heightScale = 0.36f;
    settings.spin = 0.05f;
    settings.colourAtBirth = {0.92f, 0.95f, 1.f, 0.15f};
    settings.colourAtDeath = {0.92f, 0.95f, 1.f, 0.09f};
    settings.fadeIn = 0.35f;
    settings.fadeOut = 0.45f;
    settings.forwardScattering = 0.35f;
    settings.softDistance = 2.4f;
    settings.nearFade = 2.f;
    return settings;
}

ParticleSettings fireflyParticles(const ParticleArea& area, int count)
{
    auto settings = ParticleSettings {};
    settings.areas = {area};
    settings.lifetime = 11.f;
    settings.lifetimeSpread = 0.4f;
    keepAlive(settings, static_cast<float>(count));

    settings.velocitySpread = {0.25f, 0.1f, 0.25f};
    settings.drag = 1.4f;
    settings.turbulence = 0.42f;
    settings.turbulenceScale = 1.7f;
    settings.turbulenceRate = 0.45f;

    settings.shape = ParticleShape::Glow;
    settings.sizeAtBirth = 0.09f;
    settings.sizeAtDeath = 0.09f;
    settings.sizeVariation = 0.35f;
    settings.colourAtBirth = {0.62f, 1.f, 0.16f, 1.f};
    settings.colourAtDeath = {1.f, 0.82f, 0.2f, 1.f};
    settings.colourOverLife = 0.f;
    settings.brightnessVariation = 0.35f;
    settings.fadeIn = 0.12f;
    settings.fadeOut = 0.2f;
    settings.emission = 9.f;
    settings.lighting = 0.f;
    settings.additive = 1.f;
    settings.blinkRate = 0.36f;
    settings.blinkDepth = 0.97f;
    settings.softDistance = 0.05f;
    return settings;
}

ParticleSettings leafParticles(const ParticleArea& canopy,
                               float floor,
                               int count,
                               const Vec3& wind)
{
    auto settings = ParticleSettings {};
    settings.areas = {canopy};
    settings.lifetime = 14.f;
    settings.lifetimeSpread = 0.3f;
    keepAlive(settings, static_cast<float>(count));

    settings.velocitySpread = {0.4f, 0.2f, 0.4f};
    settings.gravity = {0.f, -2.f, 0.f};
    settings.drag = 2.4f;
    settings.wind = wind;
    settings.turbulence = 0.65f;
    settings.turbulenceScale = 1.8f;
    settings.turbulenceRate = 0.5f;
    settings.floor = floor;

    settings.shape = ParticleShape::Leaf;
    settings.sizeAtBirth = 0.055f;
    settings.sizeAtDeath = 0.055f;
    settings.sizeVariation = 0.4f;
    settings.spin = 3.2f;
    settings.colourAtBirth = {0.42f, 0.4f, 0.06f, 1.f};
    settings.colourAtDeath = {0.62f, 0.16f, 0.03f, 1.f};
    settings.colourOverLife = 0.f;
    settings.brightnessVariation = 0.35f;
    settings.fadeIn = 0.04f;
    settings.fadeOut = 0.12f;
    settings.softDistance = 0.004f;
    return settings;
}

ParticleSettings emberParticles(const Vector<ParticleArea>& coals,
                                float sparksPerSecond)
{
    auto settings = ParticleSettings {};
    settings.areas = coals;
    settings.lifetime = 2.6f;
    settings.lifetimeSpread = 0.65f;
    keepRate(settings, sparksPerSecond);

    settings.velocity = {0.f, 1.f, 0.f};
    settings.velocitySpread = {0.25f, 0.6f, 0.25f};
    settings.gravity = {0.f, 1.5f, 0.f};
    settings.drag = 1.3f;
    settings.turbulence = 0.85f;
    settings.turbulenceScale = 0.9f;
    settings.turbulenceRate = 0.9f;

    settings.shape = ParticleShape::Glow;
    settings.sizeAtBirth = 0.036f;
    settings.sizeAtDeath = 0.016f;
    settings.sizeVariation = 0.5f;
    settings.colourAtBirth = {1.f, 0.42f, 0.09f, 1.f};
    settings.colourAtDeath = {0.75f, 0.07f, 0.01f, 1.f};
    settings.brightnessVariation = 0.5f;
    settings.fadeIn = 0.03f;
    settings.fadeOut = 0.5f;
    settings.emission = 14.f;
    settings.lighting = 0.f;
    settings.additive = 1.f;
    settings.blinkRate = 4.f;
    settings.blinkDepth = 0.45f;
    settings.softDistance = 0.02f;
    return settings;
}

ParticleSettings waterfallMistParticles(const ParticleArea& foot)
{
    auto settings = ParticleSettings {};
    settings.areas = {foot};
    settings.lifetime = 2.4f;
    settings.lifetimeSpread = 0.4f;
    auto width = 2.f * std::max(foot.halfExtent.x, foot.halfExtent.z);
    keepRate(settings, std::clamp(width * 28.f, 20.f, 160.f));

    settings.velocity = {0.f, 1.1f, 0.f};
    settings.velocitySpread = {0.5f, 0.6f, 0.5f};
    settings.outwardSpeed = 0.35f;
    settings.gravity = {0.f, -0.7f, 0.f};
    settings.drag = 1.1f;
    settings.turbulence = 0.35f;
    settings.turbulenceScale = 1.2f;
    settings.turbulenceRate = 0.6f;

    settings.shape = ParticleShape::Puff;
    settings.sizeAtBirth = 0.22f;
    settings.sizeAtDeath = 0.8f;
    settings.sizeVariation = 0.45f;
    settings.spin = 0.35f;
    settings.colourAtBirth = {0.93f, 0.96f, 1.f, 0.27f};
    settings.colourAtDeath = {0.93f, 0.96f, 1.f, 0.05f};
    settings.fadeIn = 0.12f;
    settings.fadeOut = 0.6f;
    settings.forwardScattering = 0.45f;
    settings.softDistance = 0.6f;
    settings.nearFade = 1.f;
    return settings;
}

ParticleSettings waterfallDropletParticles(const ParticleArea& foot)
{
    auto settings = ParticleSettings {};
    settings.areas = {foot};
    settings.lifetime = 0.75f;
    settings.lifetimeSpread = 0.5f;
    auto width = 2.f * std::max(foot.halfExtent.x, foot.halfExtent.z);
    keepRate(settings, width * 700.f);

    settings.velocity = {0.f, 2.1f, 0.f};
    settings.velocitySpread = {0.8f, 1.4f, 0.8f};
    settings.outwardSpeed = 0.35f;
    settings.gravity = {0.f, -9.8f, 0.f};
    settings.drag = 0.4f;
    settings.turbulence = 0.5f;
    settings.turbulenceScale = 0.6f;

    settings.shape = ParticleShape::Streak;
    settings.sizeAtBirth = 0.0045f;
    settings.sizeAtDeath = 0.003f;
    settings.sizeVariation = 0.6f;
    settings.streakSeconds = 0.02f;
    settings.colourAtBirth = {0.85f, 0.92f, 1.f, 0.6f};
    settings.colourAtDeath = {0.85f, 0.92f, 1.f, 0.4f};
    settings.brightnessVariation = 0.4f;
    settings.fadeIn = 0.05f;
    settings.fadeOut = 0.3f;
    settings.forwardScattering = 0.5f;
    settings.softDistance = 0.03f;
    settings.nearFade = 0.5f;
    return settings;
}
} // namespace EACPModels::Blocks
