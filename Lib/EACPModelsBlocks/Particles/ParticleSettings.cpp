#include "ParticleSettings.h"

#include "ParticleClock.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
float particleRateWithin(const ParticleSettings& settings)
{
    auto longestLife =
        std::max(settings.lifetime, 0.f) + 3.f * ParticleClock::stepSeconds;
    auto mostPerSecond = static_cast<float>(settings.capacity) / longestLife;
    return std::clamp(settings.rate, 0.f, std::max(mostPerSecond, 0.f));
}

ParticleSettings withParticleDensity(ParticleSettings settings, float density)
{
    auto share = std::max(density, 0.f);
    settings.rate *= share;
    settings.capacity = std::max(
        1,
        static_cast<int>(std::ceil(static_cast<float>(settings.capacity) * share)));
    return settings;
}

float particleDensityFor(ParticleQuality quality)
{
    switch (quality)
    {
        case ParticleQuality::High:
            return 1.f;
        case ParticleQuality::Medium:
            return 0.5f;
        case ParticleQuality::Low:
            return 0.25f;
    }

    return 1.f;
}
} // namespace EACPModels::Blocks
