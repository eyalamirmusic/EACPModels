#include "ParticleField.h"

#include "../Program/VectorPacking.h"
#include "ParticleMotion.h"

#include <algorithm>
#include <utility>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto nearestLightDistanceSquared = 0.25f;

Vec3 clampToZero(const Vec3& value)
{
    return max(value, Vec3 {});
}

float inverseOrZero(float value)
{
    return value > 0.f ? 1.f / value : 0.f;
}

float squaredDistanceToBox(const Vec3& point, const ParticleField& field)
{
    auto offset = point - field.centre;
    auto outside =
        clampToZero(Vec3 {std::abs(offset.x), std::abs(offset.y), std::abs(offset.z)}
                    - field.halfExtents);
    return outside.x * outside.x + outside.y * outside.y + outside.z * outside.z;
}

float reachOf(const PunctualLight& light, const ParticleField& field)
{
    auto distanceSquared = squaredDistanceToBox(light.position, field);

    if (light.type == LightType::Directional
        || (light.range > 0.f && distanceSquared > light.range * light.range))
        return 0.f;

    auto brightness = std::max({light.colour.x, light.colour.y, light.colour.z});
    return brightness * light.intensity
           / std::max(distanceSquared, nearestLightDistanceSquared);
}

ParticleMotion::AxisInputs<float>
    axisInputs(float centre, float reach, float drift, float wander)
{
    return {centre, reach, drift, wander};
}
} // namespace

PackedParticleField packParticleField(const ParticleField& field, float seconds)
{
    auto half = clampToZero(field.halfExtents);
    auto amplitude = std::max(field.wanderAmplitude, 0.f);
    auto wander = min(half, Vec3 {amplitude, amplitude, amplitude});
    auto reach = half - wander;
    auto minRadius = std::max(field.minSize, 0.f) * 0.5f;
    auto maxRadius = std::max(field.maxSize * 0.5f, minRadius);
    auto lifeRate = inverseOrZero(field.lifetime);

    auto driftRate = Vec3 {field.drift.x * inverseOrZero(reach.x * 2.f),
                           field.drift.y * inverseOrZero(reach.y * 2.f),
                           field.drift.z * inverseOrZero(reach.z * 2.f)};

    auto packed = PackedParticleField {};
    packed.centre = withW(field.centre, seconds);
    packed.reach = withW(reach, std::max(field.wanderSpeed, 0.f));
    packed.drift = withW(driftRate, lifeRate);
    packed.wander = withW(wander, lifeRate > 0.f ? 1.f : 0.f);
    packed.shape = {minRadius,
                    maxRadius,
                    std::max(field.flickerRate, 0.f),
                    std::clamp(field.flickerDepth, 0.f, 1.f)};
    packed.colour = withW(field.colour * std::max(field.intensity, 0.f),
                          std::clamp(field.anisotropy, -0.95f, 0.95f));
    packed.fades = {1.f / std::max(field.softDistance, 1e-4f),
                    1.f / std::max(field.nearFadeDistance, 1e-4f),
                    0.f,
                    0.f};
    packed.seed = ParticleMotion::hashBits<std::uint32_t>(field.seed + 0x9e3779b9u);
    return packed;
}

ParticleState getParticleAt(const ParticleField& field, int index, float seconds)
{
    auto packed = packParticleField(field, seconds);

    auto inputs = ParticleMotion::FieldInputs<float, std::uint32_t> {
        .x = axisInputs(
            packed.centre.x, packed.reach.x, packed.drift.x, packed.wander.x),
        .y = axisInputs(
            packed.centre.y, packed.reach.y, packed.drift.y, packed.wander.y),
        .z = axisInputs(
            packed.centre.z, packed.reach.z, packed.drift.z, packed.wander.z),
        .time = packed.centre.w,
        .wanderSpeed = packed.reach.w,
        .minRadius = packed.shape.x,
        .maxRadius = packed.shape.y,
        .flickerRate = packed.shape.z,
        .flickerDepth = packed.shape.w,
        .lifeRate = packed.drift.w,
        .fadesLife = packed.wander.w,
        .seed = packed.seed};

    auto state = ParticleMotion::evaluate(inputs, static_cast<std::uint32_t>(index));
    return {{state.x, state.y, state.z}, state.radius, state.brightness};
}

int getParticleCount(const ParticleField& field)
{
    const auto& half = field.halfExtents;
    auto empty = half.x < 0.f || half.y < 0.f || half.z < 0.f || field.maxSize <= 0.f
                 || field.intensity <= 0.f;
    return empty ? 0 : std::clamp(field.count, 0, maxParticlesPerField);
}

Bounds getParticleBounds(const ParticleField& field)
{
    auto radius = std::max(field.minSize, field.maxSize) * 0.5f;
    auto reach = clampToZero(field.halfExtents) + Vec3 {radius, radius, radius};
    auto bounds = Bounds {};
    bounds.include(field.centre - reach);
    bounds.include(field.centre + reach);
    return bounds;
}

Vector<int> pickParticleLights(Span<const PunctualLight> lights,
                               const ParticleField& field)
{
    auto ranked = Vector<std::pair<float, int>> {};

    for (int index = 0; index < static_cast<int>(lights.size()); ++index)
        if (auto reach = reachOf(lights[index], field); reach > 0.f)
            ranked.add({reach, index});

    std::stable_sort(ranked.begin(),
                     ranked.end(),
                     [](const auto& a, const auto& b) { return a.first > b.first; });

    auto picked = Vector<int> {};

    for (const auto& [reach, index]: ranked)
        if (static_cast<int>(picked.size()) < maxParticleLights)
            picked.add(index);

    return picked;
}
} // namespace EACPModels::Blocks
