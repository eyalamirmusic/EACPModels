#include "TempleWeather.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SunkenTempleDemo
{
namespace
{
// Metres a second for each unit of the plants' wind: about 3 in a gale.
constexpr auto windSpeed = 2.5f;
constexpr auto fallingSpeed = 8.6f;

constexpr auto fireColour = Vec3 {1.f, 0.46f, 0.15f};
constexpr auto fireIntensity = 5.f;
constexpr auto fireRange = 17.f;
constexpr auto fireLightHeight = 0.55f;
constexpr auto flameFootBelowNode = 0.14f;

// The storm breaks a little over the gateway's east side: a cold light that
// rakes the guardian's face and glances off the wet stone.
constexpr auto stormLightColour = Vec3 {0.60f, 0.79f, 1.f};
constexpr auto stormIlluminance = 2.2f;
constexpr auto stormLightAzimuth = 62.f;
constexpr auto stormLightElevation = 34.f;

constexpr auto lightningColour = Vec3 {0.72f, 0.83f, 1.f};
constexpr auto lightningIlluminance = 5.f;
// Little enough for the bolt to stand out from the sky between the trees.
constexpr auto lightningOnSky = 0.3f;
// Rain and mist would scatter a sun as bright into a white veil.
constexpr auto lightningInShafts = 0.12f;

// Of the drops that strike the pool, one in so many rings it: more would only
// roughen the water.
constexpr auto hitsPerRing = 9;

constexpr auto waterfallDropsPerSecond = 14.f;

Blocks::ShelterMap shelterOf(const Model& model, const Pool& pool)
{
    // The courtyard and its galleries alone: the hills around would leave each
    // cell wider than a paving stone. Leaves let the rain through.
    constexpr auto court = Blocks::ShelterGrid {
        .origin = {-14.f, -15.f}, .size = {28.f, 34.f}, .columns = 448, .rows = 544};
    auto shelter = Blocks::ShelterMap::fromModel(model, court, plantMaterials);
    shelter.addRectangle(pool.origin, pool.size, pool.level);
    return shelter;
}

Blocks::WaterfallSettings waterfallFrom(const WaterfallMouth& mouth,
                                        const Pool& pool)
{
    auto settings = Blocks::WaterfallSettings {};
    settings.source = mouth.lip;
    settings.width = mouth.width;
    settings.landingLevel = pool.level;
    settings.mirror = Blocks::EffectMirror {.level = pool.level};
    return settings;
}

// The whole courtyard at the pool's level: crowns stand on whatever is over
// it, and of the hits only the pool's are out in the open.
Blocks::ParticleSettings splashesOver(const Pool& pool,
                                      const Blocks::ShelterMap& shelter)
{
    auto court = Blocks::ParticleArea {};
    court.centre = {0.f, pool.level, 1.f};
    court.halfExtent = {9.f, 0.f, 12.f};
    auto settings = Blocks::splashParticles({court}, 13.f);
    settings.shelter = &shelter;
    return settings;
}

// Drops that leave the lip beside the sheet and fall with it.
Blocks::ParticleSettings straysOf(const Blocks::WaterfallSettings& fall)
{
    auto lip = Blocks::ParticleArea {};
    lip.centre = fall.source;
    lip.halfExtent = {0.45f * fall.width, 0.01f, 0.03f};
    auto settings = Blocks::waterfallDropletParticles(lip);
    settings.velocity = fall.direction * (fall.speed * 1.15f);
    settings.velocitySpread = {0.22f, 0.12f, 0.2f};
    settings.outwardSpeed = 0.f;
    settings.gravity = {0.f, -fall.gravity, 0.f};
    settings.drag = 0.f;
    settings.lifetime = fall.airtime();
    settings.lifetimeSpread = 0.f;
    settings.fadeOut = 0.05f;
    settings.sizeAtDeath = settings.sizeAtBirth;
    settings.seed = 9;
    return settings;
}

// Threads of water a few metres off, and none before the lens.
Blocks::ParticleSettings rainNearby()
{
    auto rain =
        Blocks::rainParticles({.halfExtent = {9.f, 6.f, 9.f}, .streaks = 7000});
    rain.sizeAtBirth = rain.sizeAtDeath = 0.0013f;
    rain.streakSeconds = 0.05f;
    rain.colourAtBirth.w = rain.colourAtDeath.w = 0.6f;
    rain.nearFade = 3.f;
    rain.lighting = 0.7f;
    rain.forwardScattering = 0.35f;
    return rain;
}

// The veil behind them, between the columns and the trees.
Blocks::ParticleSettings rainFarOff()
{
    auto rain =
        Blocks::rainParticles({.halfExtent = {17.f, 9.f, 17.f}, .streaks = 17000});
    rain.sizeAtBirth = rain.sizeAtDeath = 0.0024f;
    rain.streakSeconds = 0.06f;
    rain.colourAtBirth.w = rain.colourAtDeath.w = 0.45f;
    rain.nearFade = 9.f;
    rain.lighting = 0.7f;
    rain.forwardScattering = 0.35f;
    rain.seed = 21;
    return rain;
}

Blocks::AtmosphereLight mixed(const Blocks::AtmosphereLight& first,
                              const Blocks::AtmosphereLight& second)
{
    auto one = first.getIlluminance();
    auto two = second.getIlluminance();
    auto toward = first.toward * (one.x + one.y + one.z)
                  + second.toward * (two.x + two.y + two.z);

    return Blocks::AtmosphereLight::from(
        length(toward) > 1e-4f ? normalize(toward) : first.toward, one + two);
}

float skyClosedShareOf(const TempleMoment& moment)
{
    auto share = std::clamp((moment.overcast - 0.6f) / 0.4f, 0.f, 1.f);
    return share * share * (3.f - 2.f * share);
}

Vec3 windOf(const TempleMoment& moment)
{
    auto wind = windFor(moment);
    auto speed = windSpeed * wind.strength;
    return {wind.heading.x * speed, 0.f, wind.heading.y * speed};
}
} // namespace

TempleWeather::TempleWeather(const Model& model,
                             const Pool& pool,
                             DeviceQuality qualityToUse)
    : quality(qualityToUse)
    , shelter(shelterOf(model, pool))
    , waterfall(waterfallFrom(findWaterfallMouth(model), pool))
    , rainHits(splashesOver(pool, shelter))
{
    auto seed = 0.f;

    for (const auto& place: findBraziers(model))
    {
        auto fire = Blocks::Flame {};
        fire.foot = place - Vec3 {0.f, flameFootBelowNode, 0.f};
        fire.halfWidth = 0.6f;
        fire.height = 1.55f;
        fire.seed = seed;
        flames.fires.add(fire);
        seed += 0.43f;
    }

    flames.mirror = Blocks::EffectMirror {.level = pool.level};
    addParticles(pool);
}

void TempleWeather::addParticles(const Pool& pool)
{
    using namespace Blocks;

    auto density =
        particleDensityFor(quality == DeviceQuality::Full ? ParticleQuality::High
                                                          : ParticleQuality::Low);
    auto add = [&](const ParticleSettings& settings)
    { return &particles.add(withParticleDensity(settings, density)); };

    auto middle = Vec3 {pool.origin.x + 0.5f * pool.size.x,
                        pool.level,
                        pool.origin.y + 0.5f * pool.size.y};
    auto half = Vec3 {0.5f * pool.size.x, 0.f, 0.5f * pool.size.y};
    auto areaOver = [&](float height, const Vec3& extent)
    { return ParticleArea {middle + Vec3 {0.f, height, 0.f}, extent}; };

    // Wide and faint, or a low sun behind it would light each puff as a lamp.
    auto lying =
        mistParticles(areaOver(0.22f, {half.x * 0.9f, 0.12f, half.z * 0.9f}));
    lying.sizeAtBirth = 2.1f;
    lying.sizeAtDeath = 3.4f;
    lying.heightScale = 0.26f;
    lying.colourAtBirth.w = 0.085f;
    lying.colourAtDeath.w = 0.05f;
    lying.forwardScattering = 0.12f;
    air.poolMist = add(lying);

    auto foot = ParticleArea {};
    foot.centre = waterfall.getSettings().landing();
    foot.halfExtent = {0.5f * waterfall.getSettings().width, 0.02f, 0.1f};
    auto spray = waterfallMistParticles(foot);
    spray.sizeAtBirth = 0.3f;
    spray.sizeAtDeath = 1.3f;
    spray.colourAtBirth.w = 0.12f;
    spray.colourAtDeath.w = 0.03f;
    spray.forwardScattering = 0.12f;
    air.spray = add(spray);
    air.droplets = add(waterfallDropletParticles(foot));
    air.strays = add(straysOf(waterfall.getSettings()));

    air.leavesOverWater =
        add(leafParticles(areaOver(6.f, {half.x * 0.8f, 1.2f, half.z * 0.85f}),
                          pool.level + 0.01f,
                          45));

    auto overStone = leafParticles({}, 0.38f, 45);
    overStone.areas = {{{-7.2f, 6.f, 1.f}, {1.3f, 1.2f, 9.f}},
                       {{7.2f, 6.f, 1.f}, {1.3f, 1.2f, 9.f}},
                       {{0.f, 6.f, 9.6f}, {6.f, 1.2f, 2.6f}}};
    overStone.seed = 5;
    air.leavesOverStone = add(overStone);

    air.splashes = add(splashesOver(pool, shelter));

    auto nearby = rainNearby();
    nearby.shelter = &shelter;
    air.rain = add(nearby);

    auto farOff = rainFarOff();
    farOff.shelter = &shelter;
    air.farRain = add(farOff);

    auto coals = Vector<ParticleArea> {};

    for (const auto& fire: flames.fires)
        coals.add({fire.foot + Vec3 {0.f, 0.3f, 0.f}, {0.3f, 0.1f, 0.3f}, true});

    air.embers = add(emberParticles(coals, 60.f));

    auto lights = fireflyParticles({}, 90);
    lights.areas = {{middle + Vec3 {0.f, 1.f, 0.f}, {half.x, 0.75f, half.z}},
                    {{-8.6f, 1.5f, 0.f}, {2.f, 1.f, 8.f}},
                    {{8.f, 1.5f, 0.f}, {2.f, 1.f, 8.f}}};
    lights.areas[0].weight = 1.4f;
    lights.sizeAtBirth = lights.sizeAtDeath = 0.045f;
    lights.nearFade = 1.6f;
    air.fireflies = add(lights);
}

void TempleWeather::attachTo(RenderOptions& options)
{
    options.particleSystem = &particles;
    options.effects = {&bolt, &waterfall, &flames};
    options.wetness.shelter = &shelter;
}

void TempleWeather::showFrom(const Vec3& eye,
                             const Pool& pool,
                             RenderOptions& options)
{
    // By then the water has closed over the whole lens and hides what stands
    // above it, but not the mist and the spray that reach into it.
    auto closesOver = pool.level - 1.5f * options.waterSurface.lensDistance;

    if (eye.y >= closesOver || !pool.contains(eye))
        return attachTo(options);

    options.particleSystem = nullptr;
    options.effects.clear();
}

Vec2 TempleWeather::getWaterfallLanding() const
{
    auto landing = waterfall.getSettings().landing();
    return {landing.x, landing.z};
}

void TempleWeather::follow(const TempleMoment& moment, float loopTime)
{
    auto wind = windOf(moment);
    storm = skyClosedShareOf(moment);

    for (auto* rain: {air.rain, air.farRain})
    {
        rain->settings().velocity = {wind.x, -fallingSpeed, wind.z};
        rain->setIntensity(moment.rain);
    }

    for (auto* leaves: {air.leavesOverWater, air.leavesOverStone})
    {
        leaves->settings().wind = wind * 0.35f;
        leaves->setIntensity(moment.leaves);
    }

    air.poolMist->settings().wind = wind * 0.12f + Vec3 {0.05f, 0.f, 0.09f};
    air.poolMist->setIntensity(moment.poolMist);
    air.splashes->setIntensity(moment.rain);
    air.spray->setIntensity(0.25f + 0.75f * moment.waterfall);
    air.droplets->setIntensity(moment.waterfall);
    air.strays->setIntensity(moment.waterfall);
    air.embers->settings().wind = wind * 0.5f;
    air.embers->setIntensity(moment.fire);
    air.fireflies->setIntensity(moment.fireflies);

    waterfall.setFlow(moment.waterfall);
    flames.wind = wind.x * 0.22f;

    for (auto& fire: flames.fires)
        fire.strength = moment.fire;

    lightning = lightningAt(loopTime);
    bolt.brightness = lightning.flash;
    bolt.height = lightning.height;
    bolt.boltRadiance = lightning.radiance;
    bolt.seed = lightning.seed;
}

void TempleWeather::strikeBefore(const Vec3& eye)
{
    auto away = Vec3 {lightning.place.x - eye.x, 0.f, lightning.place.y - eye.z};
    bolt.distance = std::max(length(away), 1.f);
    bolt.toward = away * (1.f / bolt.distance);
}

void TempleWeather::jumpTo(const TempleMoment& moment, float loopTime)
{
    follow(moment, loopTime);
    effectSeconds = loopTime;
    pendingSeconds = 0.f;

    for (auto* emitter: {air.poolMist,
                         air.spray,
                         air.droplets,
                         air.strays,
                         air.leavesOverWater,
                         air.leavesOverStone,
                         air.splashes,
                         air.rain,
                         air.farRain,
                         air.embers,
                         air.fireflies})
        emitter->prewarm(emitter->settings().lifetime);

    rainHits.prewarm(air.splashes->settings().lifetime, moment.rain);
}

void TempleWeather::advance(const TempleMoment& moment,
                            float loopTime,
                            float seconds,
                            Blocks::RippleSimulation& ripples)
{
    follow(moment, loopTime);
    effectSeconds += seconds;
    pendingSeconds += seconds;
    ringWater(moment, seconds, ripples);
}

void TempleWeather::ringWater(const TempleMoment& moment,
                              float seconds,
                              Blocks::RippleSimulation& ripples)
{
    waterfallDropsDue +=
        waterfallDropsPerSecond * (0.4f + 0.6f * moment.waterfall) * seconds;
    auto landing = waterfall.getSettings().landing();
    auto reach = 0.5f * waterfall.getSettings().width;

    for (; waterfallDropsDue >= 1.f; waterfallDropsDue -= 1.f)
        ripples.addDrop({landing.x + random.get(-reach, reach),
                         landing.z + random.get(-0.1f, 0.1f)},
                        random.get(0.1f, 0.18f),
                        random.get(0.06f, 0.12f) * (0.6f + 0.6f * moment.waterfall));

    for (const auto& hit: rainHits.advance(seconds, moment.rain))
        if (++hitsSeen % hitsPerRing == 0)
            ripples.addDrop(
                hit.getCentre(), 0.08f + 0.07f * hit.strength, 0.14f * hit.strength);
}

void TempleWeather::lightFires(GpuModel& gpuModel) const
{
    auto lights = Vector<PunctualLight> {};

    for (const auto& light: gpuModel.lights)
        if (light.type != LightType::Point)
            lights.add(light);

    for (const auto& fire: flames.fires)
    {
        if (fire.strength <= 0.01f)
            continue;

        auto flicker = Blocks::flameFlicker(effectSeconds, fire.seed);
        auto light = PunctualLight {};
        light.type = LightType::Point;
        light.position =
            fire.foot + Vec3 {0.f, fireLightHeight + 0.12f * (flicker - 1.f), 0.f};
        light.colour = fireColour;
        light.intensity = fireIntensity * fire.strength * flicker;
        light.range = fireRange;
        light.size = 0.25f;
        // In the storm its light drowns them, and they would cost as much.
        light.castsShadows = quality == DeviceQuality::Full && storm < 0.5f;
        lights.add(light);
    }

    auto hadFires = lights.size() != gpuModel.lights.size();
    auto hasFires = lights.size() > 1;

    if (hadFires || hasFires)
        replaceLights(gpuModel, lights);
}

void TempleWeather::light(GpuModel& gpuModel,
                          RenderOptions& options,
                          KeyLight& keyLight,
                          const Blocks::Atmosphere& atmosphere)
{
    // The storm's mist is no brighter than the wet stone it hangs behind.
    constexpr auto stormMistBrightness = 0.7f;
    options.fog.haze.colour =
        options.fog.haze.colour * std::lerp(1.f, stormMistBrightness, storm);

    auto flash = lightning.flash;
    auto fromSky = mixed(atmosphere.getKeyLight(),
                         Blocks::AtmosphereLight::from(
                             towardAzimuth(stormLightAzimuth, stormLightElevation),
                             stormLightColour * (stormIlluminance * storm)));
    auto fromFlash = Blocks::AtmosphereLight::from(
        lightning.towardLight, lightningColour * (lightningIlluminance * flash));
    auto flashRules = fromFlash.getIlluminance().z > fromSky.getIlluminance().z;
    auto lit = flashRules ? fromFlash : fromSky;
    keyLight.apply(gpuModel, lit);
    lightFires(gpuModel);

    // The shrine stands between the fall and a light behind it.
    auto sunlight = std::clamp(0.45f + 1.2f * lit.toward.z, 0.12f, 0.8f);
    waterfall.setSunlight(sunlight);

    for (auto* spray: {air.spray, air.droplets, air.strays})
        spray->settings().lighting = 0.25f + 0.8f * sunlight;

    // A flash would freeze every streak in white.
    for (auto* rain: {air.rain, air.farRain})
        rain->settings().lighting = 0.7f / (1.f + 2.f * flash);

    // The clouds, their reflections and the mist light up with it.
    auto brighter = 1.f + lightningOnSky * flash;
    options.environmentIntensity = brighter;
    options.fog.haze.colour = options.fog.haze.colour * brighter;

    if (flash > 0.f)
        options.lightShafts.density *= lightningInShafts;

    // Traced shadows gather over many frames; a flash has only a few, and
    // takes the maps' sharp ones.
    options.rtShadows = options.rtReflections && flash <= 0.f;

    if (lightning.isStriking)
        options.autoExposure.deltaSeconds = 0.f;

    options.effectSeconds = effectSeconds;
}

void TempleWeather::simulate(GPU::Frame& frame)
{
    auto pass = frame.beginCompute("Particles");
    particles.simulate(pass, std::exchange(pendingSeconds, 0.f));
}
} // namespace SunkenTempleDemo
