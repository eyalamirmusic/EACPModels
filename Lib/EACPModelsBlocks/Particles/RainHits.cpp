#include "RainHits.h"

#include "../Shelter/ShelterMap.h"
#include "ParticleRandom.h"

namespace EACPModels::Blocks
{
RainHits::RainHits(const ParticleSettings& splashes)
    : settings(splashes)
{
}

const Vector<RainHit>& RainHits::advance(float seconds, float intensity)
{
    hits.clear();

    for (const auto& step: clock.advance(settings, seconds, intensity))
        for (auto order = 0u; order < step.numBorn; ++order)
        {
            auto serial = step.firstBorn + order;
            auto place = particlePlaceInArea(settings, serial);

            if (settings.shelter != nullptr && settings.shelter->isSheltered(place))
                continue;

            auto hit = RainHit {};
            hit.position = place;
            hit.strength =
                0.4f
                + 0.6f * particleRandom(serial, settings.seed, ParticleDraw::Size);
            hit.radius = radius * hit.strength;
            hits.add(hit);
        }

    return hits;
}

void RainHits::prewarm(float seconds, float intensity)
{
    clock.restart();
    clock.advance(settings, seconds, intensity);
}
} // namespace EACPModels::Blocks
