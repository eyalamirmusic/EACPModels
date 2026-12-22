#include "Atmosphere.h"
#include "AtmosphereMaths.h"
#include "CloudNoise.h"

#include "../Volumetrics/LightShaftPrograms.h"

#include <eacp/Core/Maths/Constants.h>

#include <cmath>

namespace EACPModels::Blocks
{
using namespace AtmosphereMaths;
using eacp::Maths::pi;
using eacp::Maths::twoPi;

namespace
{
constexpr auto cloudHeight = 2.f;
constexpr auto directLightThroughStorm = 0.02f;

Vec3 unitOr(const Vec3& direction, const Vec3& fallback)
{
    auto size = length(direction);
    return size > 1e-6f ? direction / size : fallback;
}

float strongest(const Vec3& colour)
{
    return std::max({colour.x, colour.y, colour.z});
}

float mixed(float from, float to, float amount)
{
    return from + (to - from) * amount;
}

Vec3 mixed(const Vec3& from, const Vec3& to, float amount)
{
    return from * (1.f - amount) + to * amount;
}

Vec3 finite(const Vec3& direction)
{
    return std::isfinite(length(direction)) ? direction : Vec3 {0.f, 1.f, 0.f};
}
} // namespace

AtmosphereLight AtmosphereLight::from(const Vec3& toward, const Vec3& illuminance)
{
    auto light = AtmosphereLight {};
    light.toward = toward;
    light.intensity = strongest(illuminance);

    if (light.intensity > 1e-12f)
        light.colour = illuminance / light.intensity;

    return light;
}

Vec3 AtmosphereLight::getIlluminance() const
{
    return colour * intensity;
}

Vec2 horizontalHeading(const Vec3& direction)
{
    auto size = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    return size > 1e-5f ? Vec2 {direction.x / size, direction.z / size}
                        : Vec2 {1.f, 0.f};
}

float hazePhase(float cosTheta, float anisotropy)
{
    auto g = anisotropy;
    return henyeyGreenstein(cosTheta, g) * 1.5f * (1.f + cosTheta * cosTheta)
           / (2.f + g * g);
}

Atmosphere::Atmosphere()
    : Atmosphere(AtmosphereSettings {})
{
}

Atmosphere::Atmosphere(const AtmosphereSettings& settingsToUse)
{
    set(settingsToUse);
}

void Atmosphere::set(const AtmosphereSettings& settingsToUse)
{
    begin(settingsToUse);

    while (!advance())
        continue;
}

void Atmosphere::begin(const AtmosphereSettings& settingsToUse)
{
    settings = settingsToUse;
    settings.overcast = std::clamp(settings.overcast, 0.f, 1.f);
    settings.mieAnisotropy = std::clamp(settings.mieAnisotropy, -0.95f, 0.95f);
    settings.eyeAltitude = std::clamp(settings.eyeAltitude, 0.001f, 50.f);
    next = Part::Air;
}

bool Atmosphere::advance()
{
    switch (next)
    {
        case Part::Air:
            buildAir();
            next = Part::Sun;
            break;
        case Part::Sun:
            sunScattering.build(medium,
                                multiple,
                                settings.sunIlluminance,
                                towardSun.y,
                                settings.eyeAltitude);
            next = Part::Moon;
            break;
        case Part::Moon:
            moonScattering.build(medium,
                                 multiple,
                                 settings.moonIlluminance,
                                 towardMoon.y,
                                 settings.eyeAltitude);
            next = Part::Clouds;
            break;
        case Part::Clouds:
            updateClouds();
            next = Part::Whole;
            break;
        case Part::Whole:
            break;
    }

    return next == Part::Whole;
}

void Atmosphere::setBetween(const Atmosphere& from,
                            const Atmosphere& to,
                            float amount)
{
    if (amount >= 1.f)
    {
        *this = to;
        return;
    }

    auto blend = [&](auto& result, const auto& before, const auto& after)
    { result = before * (1.f - amount) + after * amount; };
    auto blendUnit = [&](Vec3& result, const Vec3& before, const Vec3& after)
    { result = unitOr(before * (1.f - amount) + after * amount, after); };

    const auto& a = from.settings;
    const auto& b = to.settings;
    settings = b;
    blend(settings.towardSun, a.towardSun, b.towardSun);
    blend(settings.sunIlluminance, a.sunIlluminance, b.sunIlluminance);
    blend(settings.towardMoon, a.towardMoon, b.towardMoon);
    blend(settings.moonIlluminance, a.moonIlluminance, b.moonIlluminance);
    blend(settings.nightGlow, a.nightGlow, b.nightGlow);
    blend(settings.rayleighDensity, a.rayleighDensity, b.rayleighDensity);
    blend(settings.mieDensity, a.mieDensity, b.mieDensity);
    blend(settings.ozoneDensity, a.ozoneDensity, b.ozoneDensity);
    blend(settings.mieAnisotropy, a.mieAnisotropy, b.mieAnisotropy);
    blend(settings.turbidity, a.turbidity, b.turbidity);
    blend(settings.groundAlbedo, a.groundAlbedo, b.groundAlbedo);
    blend(settings.eyeAltitude, a.eyeAltitude, b.eyeAltitude);
    blend(settings.overcast, a.overcast, b.overcast);
    blend(settings.cloudOffset, a.cloudOffset, b.cloudOffset);
    blend(settings.cloudScale, a.cloudScale, b.cloudScale);

    medium = to.medium;
    multiple = to.multiple;
    hasMedium = to.hasMedium;
    next = Part::Whole;
    sunScattering.setBetween(from.sunScattering, to.sunScattering, amount);
    moonScattering.setBetween(from.moonScattering, to.moonScattering, amount);

    blendUnit(towardSun, from.towardSun, to.towardSun);
    blendUnit(towardMoon, from.towardMoon, to.towardMoon);
    sunAzimuth = horizontalHeading(towardSun);
    moonAzimuth = horizontalHeading(towardMoon);
    blend(sunTransmittance, from.sunTransmittance, to.sunTransmittance);
    blend(moonTransmittance, from.moonTransmittance, to.moonTransmittance);

    const auto& c = from.clouds;
    const auto& d = to.clouds;
    blend(clouds.threshold, c.threshold, d.threshold);
    blend(clouds.coverage, c.coverage, d.coverage);
    blend(clouds.horizonShare, c.horizonShare, d.horizonShare);
    blend(clouds.groundShare, c.groundShare, d.groundShare);
    blend(clouds.thickRadiance, c.thickRadiance, d.thickRadiance);
    blend(clouds.thinRadiance, c.thinRadiance, d.thinRadiance);
    blend(clouds.sunLining, c.sunLining, d.sunLining);
    blend(clouds.moonLining, c.moonLining, d.moonLining);
    blend(clouds.towardLight, c.towardLight, d.towardLight);
}

void Atmosphere::buildAir()
{
    auto newMedium = AtmosphereMedium::from(settings);

    if (!hasMedium || newMedium != medium)
    {
        medium = newMedium;
        multiple.build(medium);
        hasMedium = true;
    }

    towardSun = unitOr(finite(settings.towardSun), {0.f, 1.f, 0.f});
    towardMoon = unitOr(finite(settings.towardMoon), {0.f, 1.f, 0.f});
    sunAzimuth = horizontalHeading(towardSun);
    moonAzimuth = horizontalHeading(towardMoon);
    sunTransmittance =
        atmosphereTransmittance(medium, settings.eyeAltitude, towardSun.y);
    moonTransmittance =
        atmosphereTransmittance(medium, settings.eyeAltitude, towardMoon.y);
}

void Atmosphere::updateClouds()
{
    auto overcast = settings.overcast;
    clouds.threshold = mixed(1.05f, -0.55f, overcast);
    clouds.coverage = 0.f;

    for (auto density: {0.3f, 0.5f, 0.7f})
        clouds.coverage +=
            smoothBetween(clouds.threshold, clouds.threshold + cloudEdge, density)
            / 3.f;

    clouds.horizonShare = mixed(1.f, 0.30f, overcast * overcast);
    clouds.groundShare = mixed(1.f, 0.16f, overcast);

    auto sunAtClouds = atmosphereTransmittance(medium, cloudHeight, towardSun.y)
                       * settings.sunIlluminance;
    auto moonAtClouds = atmosphereTransmittance(medium, cloudHeight, towardMoon.y)
                        * settings.moonIlluminance;
    auto facing = [](float sine) { return 0.15f + 0.85f * std::max(sine, 0.f); };

    auto skyAround = Vec3 {};

    for (auto elevation: {0.15f, 0.45f, 0.85f})
        for (auto side: {-1.f, 1.f})
        {
            auto flat = std::sqrt(1.f - elevation * elevation) * side;
            skyAround +=
                clearRadiance({sunAzimuth.x * flat, elevation, sunAzimuth.y * flat});
        }

    auto above = sunAtClouds * facing(towardSun.y)
                 + moonAtClouds * facing(towardMoon.y) + skyAround * (pi / 6.f);
    auto diffused = above * (1.f / pi);
    auto stormTint = Vec3 {0.80f, 0.95f, 1.12f};
    clouds.thickRadiance = diffused
                           * mixed(Vec3 {1.f, 1.f, 1.f}, stormTint, overcast)
                           * mixed(0.17f, 0.022f, overcast);
    clouds.thinRadiance = diffused
                          * mixed(Vec3 {1.f, 1.f, 1.f}, stormTint, overcast * 0.7f)
                          * mixed(0.46f, 0.105f, overcast);
    clouds.sunLining = sunAtClouds * 0.22f;
    clouds.moonLining = moonAtClouds * 0.22f;

    auto sunIsStronger = strongest(sunAtClouds) >= strongest(moonAtClouds);
    clouds.towardLight = sunIsStronger ? sunAzimuth : moonAzimuth;
}

const AtmosphereSettings& Atmosphere::getSettings() const
{
    return settings;
}

Vec3 Atmosphere::clearRadiance(const Vec3& direction) const
{
    auto heading = horizontalHeading(direction);
    auto from = [&](const ScatteringTable& table,
                    const Vec3& toward,
                    const Vec2& azimuth) -> Vec3
    {
        if (table.isDark())
            return {};

        auto cosAzimuth = heading.x * azimuth.x + heading.y * azimuth.y;
        auto sample = table.at(cosAzimuth, direction.y);
        auto cosTheta = eacp::Maths::dot(direction, toward);
        return sample.scattered
               + sample.mie * hazePhase(cosTheta, settings.mieAnisotropy);
    };

    auto level = 1.f - std::abs(direction.y);
    auto glow = (0.75f + 1.25f * level * level * level)
                * (0.25f + 0.75f * smoothBetween(-0.12f, 0.02f, direction.y));
    return from(sunScattering, towardSun, sunAzimuth)
           + from(moonScattering, towardMoon, moonAzimuth)
           + settings.nightGlow * glow;
}

Vec3 Atmosphere::cloudedRadiance(const Vec3& direction,
                                 const Vec3& clear,
                                 float density,
                                 float relief) const
{
    auto alpha =
        smoothBetween(clouds.threshold, clouds.threshold + cloudEdge, density);
    auto thickness = std::clamp((density - clouds.threshold) * 0.8f, 0.f, 1.f);
    auto lining = alpha * (1.f - thickness) * (1.f - thickness);
    auto sunPhase = henyeyGreenstein(eacp::Maths::dot(direction, towardSun),
                                     cloudLiningAnisotropy);
    auto moonPhase = henyeyGreenstein(eacp::Maths::dot(direction, towardMoon),
                                      cloudLiningAnisotropy);
    auto shade = std::clamp(0.5f + relief * cloudReliefGain, 0.f, 1.f);
    auto body = mixed(clouds.thinRadiance, clouds.thickRadiance, thickness)
                    * (0.55f + 0.9f * shade)
                + clouds.sunLining * (lining * sunPhase)
                + clouds.moonLining * (lining * moonPhase);

    auto drained = mixed(grey(luminanceOf(clear)), clear, horizonColourKept);
    auto horizonAir = mixed(clear, drained, settings.overcast) * clouds.horizonShare;
    auto overhead = smoothBetween(0.f, cloudHorizonFade, direction.y);
    auto cloud = mixed(horizonAir, body, overhead);
    auto sky = mixed(clear, cloud, alpha);
    auto ground = clear * clouds.groundShare;
    return mixed(ground, sky, smoothBetween(-0.03f, 0.01f, direction.y));
}

Vec3 Atmosphere::radianceToward(const Vec3& direction, CloudDetail detail) const
{
    auto clear = clearRadiance(direction);

    if (settings.overcast <= 0.f)
        return clear;

    if (detail == CloudDetail::Averaged)
    {
        auto total = Vec3 {};

        for (auto density: {0.3f, 0.5f, 0.7f})
            total += cloudedRadiance(direction, clear, density, 0.f) * (1.f / 3.f);

        return total;
    }

    const auto& noise = CloudNoise::shared();
    auto scale = cloudFrequency * settings.cloudScale
                 / (std::max(direction.y, 0.f) + cloudBend);
    auto uv = Vec2 {direction.x, direction.z} * scale + settings.cloudOffset;
    auto warp = noise.at(uv * cloudWarpFrequency) - Vec2 {0.5f, 0.5f};
    uv = uv + warp * cloudWarp;

    auto densityAt = [&](const Vec2& at)
    {
        return mixed(
            noise.at(at).x, noise.at(at * cloudDetailFrequency).y, cloudDetailShare);
    };

    auto density = densityAt(uv);
    auto relief = density - densityAt(uv + clouds.towardLight * cloudReliefStep);
    return cloudedRadiance(direction, clear, density, relief);
}

Vec3 Atmosphere::getRadiance(const Vec3& direction) const
{
    return radianceToward(unitOr(direction, {0.f, 1.f, 0.f}), CloudDetail::Shaped);
}

AtmosphereLight Atmosphere::getSunLight() const
{
    auto throughClouds = mixed(1.f, directLightThroughStorm, clouds.coverage);
    return AtmosphereLight::from(
        towardSun, sunTransmittance * settings.sunIlluminance * throughClouds);
}

AtmosphereLight Atmosphere::getMoonLight() const
{
    auto throughClouds = mixed(1.f, directLightThroughStorm, clouds.coverage);
    return AtmosphereLight::from(
        towardMoon, moonTransmittance * settings.moonIlluminance * throughClouds);
}

AtmosphereLight Atmosphere::getKeyLight() const
{
    auto sun = getSunLight();
    auto moon = getMoonLight();
    auto key = sun.intensity >= moon.intensity ? sun : moon;
    key.intensity = std::abs(sun.intensity - moon.intensity);
    return key;
}

RadianceSH Atmosphere::projectRadiance() const
{
    constexpr auto numBands = 28;
    constexpr auto numAround = 24;
    constexpr auto solidAngle = 4.f * pi / (numBands * numAround);

    auto projection = RadianceSH {};
    auto start = std::atan2(sunAzimuth.y, sunAzimuth.x);

    for (int step = 0; step < numAround; ++step)
    {
        auto azimuth = start + (static_cast<float>(step) + 0.5f) * twoPi / numAround;
        auto across = std::cos(azimuth);
        auto along = std::sin(azimuth);

        for (int band = 0; band < numBands; ++band)
        {
            auto y = (static_cast<float>(band) + 0.5f) * 2.f / numBands - 1.f;
            auto flat = std::sqrt(1.f - y * y);
            auto direction = Vec3 {across * flat, y, along * flat};
            auto radiance =
                radianceToward(direction, CloudDetail::Averaged) * solidAngle;
            auto basis = shBasis(direction);

            for (int i = 0; i < shCoefficientCount; ++i)
                projection.coefficients[i] += radiance * basis[i];
        }
    }

    return projection;
}

IrradianceSH Atmosphere::getIrradiance() const
{
    return IrradianceSH::fromRadiance(projectRadiance());
}

const ScatteringTable& Atmosphere::getSunScattering() const
{
    return sunScattering;
}

const ScatteringTable& Atmosphere::getMoonScattering() const
{
    return moonScattering;
}

const CloudState& Atmosphere::getClouds() const
{
    return clouds;
}

const Vec3& Atmosphere::getTowardSun() const
{
    return towardSun;
}

const Vec3& Atmosphere::getTowardMoon() const
{
    return towardMoon;
}

const Vec3& Atmosphere::getSunTransmittance() const
{
    return sunTransmittance;
}

const Vec3& Atmosphere::getMoonTransmittance() const
{
    return moonTransmittance;
}

float Atmosphere::getNightAmount() const
{
    return smoothBetween(0.02f, 0.22f, -towardSun.y);
}
} // namespace EACPModels::Blocks
