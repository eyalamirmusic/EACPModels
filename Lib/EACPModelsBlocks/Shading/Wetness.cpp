#include "Wetness.h"

#include "Shading.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace Shading
{
namespace
{
constexpr auto puddleRoughness = 0.035f;

template <typename Salt>
Float hashOf(const Float& x, const Float& y, const Salt& z)
{
    return fract(sin(x * 12.9898f + y * 78.233f + z * 37.719f) * 43758.547f);
}

// One ring to a cell at a time, each starting where and when it likes.
Float2 ringsAt(const Float2& position,
               const Float& rain,
               const Float& timeSeconds,
               float salt)
{
    auto cell = floor(position);
    auto phase = timeSeconds * 1.7f + hashOf(cell.x(), cell.y(), salt);
    auto life = floor(phase) + salt;
    auto age = fract(phase);

    auto falls = hashOf(cell.x(), cell.y(), life) < rain;
    auto centre = float2(hashOf(cell.x() + 17.3f, cell.y(), life),
                         hashOf(cell.x(), cell.y() + 29.1f, life))
                      * 0.3f
                  + 0.35f;
    auto offset = position - cell - centre;
    auto distance = max(length(offset), 1e-3f);
    auto band = (distance - age * 0.3f) * 26.f;
    auto wave = sin(band * 1.6f) * exp(band * band * -0.35f);
    auto fading = (1.f - age) * (1.f - age) * smoothstep(0.f, 0.05f, age);
    return offset * (select(falls, wave * fading, 0.f) / distance);
}
} // namespace

Float2 dropRingSlope(const Float2& plan, const Float& rain, const Float& timeSeconds)
{
    return ringsAt(plan * 3.3f, rain, timeSeconds, 3.f)
           + ringsAt(plan * 4.9f + 0.37f, rain, timeSeconds, 11.f)
           + ringsAt(plan * 7.1f + 0.71f, rain, timeSeconds, 23.f) * 0.7f;
}
} // namespace Shading

void WetnessUniforms::set(const Wetness& wetness,
                          float timeSeconds,
                          bool applies,
                          int shelterRecord)
{
    auto unit = [](float value) { return std::clamp(value, 0.f, 1.f); };
    auto isWet = applies && wetness.isOn();

    // The rings' clock wraps, as their hash loses its randomness far out.
    weather = Vec4 {unit(wetness.wetness),
                    unit(wetness.puddles),
                    unit(wetness.rain),
                    std::fmod(timeSeconds, 600.f)};
    shape = Vec4 {
        1.f / std::max(wetness.puddleSpacing, 0.05f), 0.f, 0.f, isWet ? 1.f : 0.f};
    shelter.set(isWet ? wetness.shelter : nullptr, shelterRecord);
}

Shading::WetSurface WetnessUniforms::applyTo(const Shading::WetSurface& dry,
                                             const InputBuffer& shelterHeights,
                                             const Float3& world,
                                             const Float3& facing,
                                             const Float& height,
                                             const Float& footprint) const
{
    auto patches = Shading::quickValueNoise(world * 1.9f);
    auto plan = float2(world.x(), world.z());

    // The edge of a dry patch wanders, along the surface and never into it.
    auto wander = (Shading::quickValueNoise(world * 3.1f + 7.7f) - 0.5f) * 0.3f;
    auto drift = float3(wander, 0.f, wander * -0.7f);
    auto along = drift - facing * dot(drift, facing);
    auto isUnderside = 1.f - smoothstep(-0.7f, -0.2f, facing.y());
    auto open = shelter.opennessAt(shelterHeights, world + along, facing)
                * (1.f - isUnderside);

    auto soaked =
        smoothstep(patches * 0.6f, patches * 0.6f + 0.4f, weather.x()) * open;

    auto onGround = float3(plan * shape.x(), 0.5f);
    auto broad = Shading::quickValueNoise(onGround);
    auto detail = Shading::quickValueNoise(onGround * 3.7f + 5.3f);
    auto ground = broad * 0.55f + detail * 0.17f + height * 0.28f;
    auto level = 0.14f + weather.y() * 0.62f;
    auto isLevel = smoothstep(0.95f, 0.99f, facing.y());
    auto gathers = isLevel * open * smoothstep(0.f, 0.02f, weather.y());
    auto puddle = smoothstep(0.f, 0.05f, level - ground) * gathers;
    auto damp = smoothstep(-0.12f, 0.f, level - ground) * gathers;
    auto wet = max(soaked, damp);

    // Water fills the pores of what is rough, so less light gets back out.
    auto porosity =
        clamp((dry.roughness - 0.25f) * 1.7f, 0.f, 1.f) * (1.f - dry.metallic);
    auto dimmed = dry.colour * (1.f - 0.5f * porosity * wet - 0.25f * puddle);
    auto grey = dimmed.x() * 0.2126f + dimmed.y() * 0.7152f + dimmed.z() * 0.0722f;
    auto richness = 1.f + 0.22f * porosity * wet;
    auto colour = max(grey + (dimmed - grey) * richness, 0.f);

    auto filmed = max(dry.roughness * (1.f - 0.5f * wet), min(dry.roughness, 0.1f));
    auto roughness = filmed + (Shading::puddleRoughness - filmed) * puddle;

    auto isNear = 1.f - smoothstep(0.012f, 0.05f, footprint);
    auto rings =
        Shading::dropRingSlope(plan, weather.z(), weather.w()) * (isNear * 0.55f);
    auto still = normalize(float3(rings.x() * -1.f, 1.f, rings.y() * -1.f));
    auto smoothed = mix(dry.normal, facing, wet * 0.2f);
    auto normal = normalize(mix(smoothed, still, puddle));

    return {colour, roughness, dry.metallic * (1.f - puddle), normal, puddle};
}
} // namespace EACPModels::Blocks
