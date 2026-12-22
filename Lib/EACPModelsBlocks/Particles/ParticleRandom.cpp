#include "ParticleRandom.h"

#include "../Shelter/ShelterMap.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
const ParticleArea& chooseArea(const Vector<ParticleArea>& areas, float chance)
{
    auto count = std::min(areas.size(), maxParticleAreas);
    auto total = 0.f;

    for (int index = 0; index < count; ++index)
        total += std::max(areas[index].weight, 0.f);

    auto passed = 0.f;

    for (int index = 0; index < count - 1; ++index)
    {
        passed += std::max(areas[index].weight, 0.f);

        if (chance * total < passed)
            return areas[index];
    }

    return areas[count - 1];
}
} // namespace

Vec3 particleBirthPlace(const ParticleSettings& settings, std::uint32_t serial)
{
    auto place = particlePlaceInArea(settings, serial);

    if (settings.shelter != nullptr && settings.shape == ParticleShape::Crown)
        place.y = std::max(place.y, settings.shelter->heightAt({place.x, place.z}));

    return place;
}

Vec3 particlePlaceInArea(const ParticleSettings& settings, std::uint32_t serial)
{
    if (settings.areas.empty())
        return {};

    auto random = [&](ParticleDraw draw)
    { return particleRandom(serial, settings.seed, draw); };

    const auto& area = chooseArea(settings.areas, random(ParticleDraw::Area));
    auto x = random(ParticleDraw::PlaceX);
    auto y = random(ParticleDraw::PlaceY) * 2.f - 1.f;
    auto z = random(ParticleDraw::PlaceZ);
    auto angle = z * eacp::Maths::twoPi;
    auto within = area.round ? Vec3 {std::sqrt(x) * std::cos(angle),
                                     y,
                                     std::sqrt(x) * std::sin(angle)}
                             : Vec3 {x * 2.f - 1.f, y, z * 2.f - 1.f};

    return area.centre
           + Vec3 {within.x * area.halfExtent.x,
                   within.y * area.halfExtent.y,
                   within.z * area.halfExtent.z};
}
} // namespace EACPModels::Blocks
