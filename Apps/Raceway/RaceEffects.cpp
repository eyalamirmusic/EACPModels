#include "RaceEffects.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace RacewayDemo
{
namespace
{
using Blocks::ParticleBirth;
using Blocks::ParticleGround;
using Blocks::ParticleSettings;
using Blocks::ParticleShape;

constexpr auto ticksPerSecond = 60.0;
// Longer than anything thrown off lives.
constexpr auto prewarmSeconds = 3.f;
constexpr auto breeze = Vec3 {0.7f, 0.05f, -0.4f};
constexpr auto fallingFreely = Vec3 {0.f, -9.8f, 0.f};

ParticleSettings suppliedParticles(int capacity, float lifetime)
{
    auto settings = ParticleSettings {};
    settings.suppliedBirths = true;
    settings.capacity = capacity;
    settings.lifetime = lifetime;
    return settings;
}

ParticleSettings tyreSmoke()
{
    auto settings = suppliedParticles(12288, 2.2f);
    settings.drag = 1.9f;
    settings.wind = breeze;
    settings.turbulence = 1.5f;
    settings.turbulenceScale = 2.2f;
    settings.turbulenceRate = 0.f;
    settings.shape = ParticleShape::Puff;
    settings.raggedness = 1.f;
    settings.stretchSeconds = 0.05f;
    settings.shadowing = 0.85f;
    settings.sizeAtBirth = 0.32f;
    settings.sizeAtDeath = 2.2f;
    settings.sizeVariation = 0.45f;
    settings.heightScale = 0.8f;
    settings.spin = 0.35f;
    // Bluish, as a camera balanced for the low sun sees white smoke, but not so
    // much that what is in the shade turns blue.
    settings.colourAtBirth = {0.46f, 0.57f, 0.75f, 0.22f};
    settings.colourAtDeath = {0.49f, 0.6f, 0.78f, 0.015f};
    settings.brightnessVariation = 0.12f;
    settings.fadeIn = 0.05f;
    settings.fadeOut = 0.7f;
    settings.forwardScattering = 0.22f;
    settings.softDistance = 0.45f;
    settings.nearFade = 1.2f;
    return settings;
}

ParticleSettings roadDust()
{
    auto settings = suppliedParticles(4096, 1.7f);
    settings.drag = 2.2f;
    settings.wind = breeze;
    settings.turbulence = 0.7f;
    settings.turbulenceScale = 2.f;
    settings.turbulenceRate = 0.f;
    settings.shape = ParticleShape::Puff;
    settings.raggedness = 0.7f;
    settings.stretchSeconds = 0.03f;
    settings.shadowing = 1.f;
    settings.sizeAtBirth = 0.14f;
    settings.sizeAtDeath = 1.3f;
    settings.sizeVariation = 0.4f;
    settings.heightScale = 0.75f;
    settings.spin = 0.3f;
    settings.colourAtBirth = {0.7f, 0.72f, 0.7f, 0.15f};
    settings.colourAtDeath = {0.74f, 0.76f, 0.74f, 0.01f};
    settings.brightnessVariation = 0.12f;
    settings.fadeIn = 0.04f;
    settings.fadeOut = 0.6f;
    settings.forwardScattering = 0.15f;
    settings.softDistance = 0.35f;
    settings.nearFade = 1.f;
    return settings;
}

ParticleSettings vergeBits()
{
    auto settings = suppliedParticles(4096, 1.4f);
    settings.gravity = fallingFreely;
    settings.drag = 0.5f;
    settings.bounce = 0.25f;
    settings.shape = ParticleShape::Leaf;
    settings.shadowing = 1.f;
    settings.sizeAtBirth = 0.021f;
    settings.sizeAtDeath = 0.021f;
    settings.sizeVariation = 0.6f;
    settings.spin = 14.f;
    settings.colourAtBirth = {0.13f, 0.17f, 0.045f, 1.f};
    settings.colourAtDeath = {0.17f, 0.11f, 0.06f, 1.f};
    settings.colourOverLife = 0.f;
    settings.brightnessVariation = 0.4f;
    settings.fadeIn = 0.01f;
    settings.fadeOut = 0.2f;
    settings.softDistance = 0.01f;
    return settings;
}

ParticleSettings rubberMarbles()
{
    auto settings = suppliedParticles(4096, 0.9f);
    settings.gravity = fallingFreely;
    settings.drag = 0.4f;
    settings.bounce = 0.35f;
    settings.shape = ParticleShape::SoftDisc;
    settings.shadowing = 1.f;
    settings.sizeAtBirth = 0.0075f;
    settings.sizeAtDeath = 0.0075f;
    settings.sizeVariation = 0.6f;
    settings.colourAtBirth = {0.018f, 0.018f, 0.02f, 1.f};
    settings.colourAtDeath = {0.11f, 0.1f, 0.09f, 1.f};
    settings.colourOverLife = 0.f;
    settings.fadeIn = 0.01f;
    settings.fadeOut = 0.2f;
    settings.softDistance = 0.006f;
    return settings;
}

ParticleSettings exhaustFlames()
{
    auto settings = suppliedParticles(256, 0.12f);
    settings.shape = ParticleShape::Puff;
    settings.sizeAtBirth = 0.05f;
    settings.sizeAtDeath = 0.115f;
    settings.sizeVariation = 0.4f;
    settings.spin = 6.f;
    settings.colourAtBirth = {1.f, 0.6f, 0.26f, 0.9f};
    settings.colourAtDeath = {1.f, 0.2f, 0.04f, 0.25f};
    settings.fadeIn = 0.02f;
    settings.fadeOut = 0.6f;
    settings.emission = 11.f;
    settings.lighting = 0.f;
    settings.additive = 1.f;
    settings.softDistance = 0.05f;
    return settings;
}

ParticleSettings floorSparks()
{
    auto settings = suppliedParticles(16384, 0.95f);
    settings.gravity = fallingFreely;
    settings.drag = 0.9f;
    settings.bounce = 0.5f;
    settings.shape = ParticleShape::Streak;
    settings.sizeAtBirth = 0.0055f;
    settings.sizeAtDeath = 0.003f;
    settings.sizeVariation = 0.5f;
    settings.streakSeconds = 0.015f;
    settings.colourAtBirth = {1.f, 0.52f, 0.17f, 1.f};
    settings.colourAtDeath = {1.f, 0.17f, 0.025f, 0.6f};
    settings.brightnessVariation = 0.6f;
    settings.fadeIn = 0.01f;
    settings.fadeOut = 0.55f;
    settings.emission = 24.f;
    settings.lighting = 0.f;
    settings.additive = 1.f;
    settings.softDistance = 0.01f;
    return settings;
}

// Random numbers that are the same whenever the same thing happens in a lap.
class Chances
{
public:
    Chances(std::int64_t tick, int source, int kind)
        : bits(Blocks::scrambleParticleBits(static_cast<std::uint32_t>(
              tick * 0x9e3779b1ll + source * 0x85ebca6bll + kind * 0xc2b2ae3dll)))
    {
    }

    std::uint32_t nextBits()
    {
        bits = Blocks::scrambleParticleBits(bits + 0x9e3779b9u);
        return bits;
    }

    // In [0, 1).
    float next() { return static_cast<float>(nextBits() >> 8u) / 16777216.f; }
    float between(float low, float high) { return std::lerp(low, high, next()); }
    float aside(float reach) { return between(-reach, reach); }

    // A whole number that is this on average.
    int countOf(float mean)
    {
        auto whole = std::floor(std::max(mean, 0.f));
        return static_cast<int>(whole) + (next() < mean - whole ? 1 : 0);
    }

private:
    std::uint32_t bits;
};

Vec3 mixed(const Vec3& a, const Vec3& b, float share)
{
    return a + (b - a) * share;
}

ParticleGround roadUnder(const CarState& car)
{
    return {car.position, car.up()};
}

// The leaders, and the car the chase camera follows.
bool popsItsExhausts(int car)
{
    return car == 0 || car == 1 || car == 4;
}
} // namespace

struct RaceEffects::Stretch
{
    const CarState& from;
    const CarState& to;
    const CarShape& shape;
    int car = 0;
    std::int64_t tick = 0;
    // On the emitters' clock.
    double clockAtStart = 0.0;
    double seconds = 0.0;
    float density = 1.f;

    Chances chancesOf(int kind, int part = 0) const
    {
        return {tick, car * 16 + part, kind};
    }

    float perTick(float perSecond) const
    {
        return perSecond * density * static_cast<float>(seconds);
    }

    ParticleBirth birthAt(float share, Chances& chances) const
    {
        auto birth = ParticleBirth {};
        birth.seconds = clockAtStart + share * seconds;
        birth.seed = chances.nextBits();
        return birth;
    }
};

RaceEffects::RaceEffects(const Race& race, RaceQuality quality)
    : density(quality == RaceQuality::Performance ? 0.5f : 1.f)
    , ticksInLap(
          std::max(1, static_cast<int>(race.getLapSeconds() * ticksPerSecond + 0.5)))
    , tickSeconds(race.getLapSeconds() / ticksInLap)
{
    dustStream.emitter = &particles.add(roadDust());
    smokeStream.emitter = &particles.add(tyreSmoke());
    vergeStream.emitter = &particles.add(vergeBits());
    marbleStream.emitter = &particles.add(rubberMarbles());
    flameStream.emitter = &particles.add(exhaustFlames());
    sparkStream.emitter = &particles.add(floorSparks());
}

void RaceEffects::jumpTo(const Race& race, double seconds)
{
    clock = prewarmSeconds;
    origin = seconds - clock;
    nextTick = static_cast<std::int64_t>(std::ceil(origin / tickSeconds));
    tickStart = race.raceAt(static_cast<double>(nextTick) * tickSeconds);
    pendingSeconds = 0.f;
    particles.prewarm(prewarmSeconds);
    throwOffUntil(race, clock);
}

void RaceEffects::advance(const Race& race, double seconds, float passed)
{
    pendingSeconds += passed;

    // Nothing has been drawn for so long, as in a minimised window, that all
    // still waiting to be born is gone by now.
    if (pendingSeconds > prewarmSeconds)
        return jumpTo(race, seconds);

    clock += passed;
    throwOffUntil(race, clock);
}

void RaceEffects::simulate(GPU::Frame& frame)
{
    auto pass = frame.beginCompute("Race effects");
    particles.simulate(pass, std::exchange(pendingSeconds, 0.f));
}

void RaceEffects::throwOffUntil(const Race& race, double clockToReach)
{
    while (static_cast<double>(nextTick) * tickSeconds < origin + clockToReach)
        throwOffTick(race, nextTick++);
}

void RaceEffects::throwOffTick(const Race& race, std::int64_t tick)
{
    auto start = static_cast<double>(tick) * tickSeconds;
    auto end = race.raceAt(start + tickSeconds);
    auto inLap = ((tick % ticksInLap) + ticksInLap) % ticksInLap;

    for (int car = 0; car < end.cars.size(); ++car)
    {
        auto stretch = Stretch {.from = tickStart.cars[car],
                                .to = end.cars[car],
                                .shape = race.getShape(car),
                                .car = car,
                                .tick = inLap,
                                .clockAtStart = start - origin,
                                .seconds = tickSeconds,
                                .density = density};

        for (int wheel = 0; wheel < 4; ++wheel)
        {
            smoke(stretch, wheel);
            raiseDust(stretch, race, wheel);
            flingMarbles(stretch, wheel);
        }

        spark(stretch);
        popExhausts(stretch);
    }

    for (auto* stream: {&dustStream,
                        &smokeStream,
                        &vergeStream,
                        &marbleStream,
                        &flameStream,
                        &sparkStream})
    {
        std::stable_sort(stream->births.begin(),
                         stream->births.end(),
                         [](const ParticleBirth& a, const ParticleBirth& b)
                         { return a.seconds < b.seconds; });
        stream->emitter->bear(stream->births);
        stream->births.clear();
    }

    tickStart = std::move(end);
}

// A tyre that slides burns, and one worked hard in a corner only hazes.
void RaceEffects::smoke(const Stretch& stretch, int wheel)
{
    constexpr auto burningRate = 230.f;
    constexpr auto scrubbingRate = 36.f;
    const auto& car = stretch.to;
    const auto& tyre = car.wheels[wheel];
    auto burning = smoothStep(0.26f, 0.85f, tyre.slip);
    auto scrubbing = smoothStep(0.1f, 0.24f, tyre.slip) * (1.f - burning)
                     * smoothStep(12.f, 30.f, car.speed);
    auto chances = stretch.chancesOf(0, wheel);
    auto isFront = wheel < 2;
    auto outward = car.left() * (wheel % 2 == 0 ? 1.f : -1.f);

    auto puff = [&](float share, float strength, float carried)
    {
        auto birth = stretch.birthAt(share, chances);
        auto place = mixed(stretch.from.wheels[wheel].contact, tyre.contact, share);
        birth.position = place + car.forward() * chances.between(-0.28f, 0.05f)
                         + outward * chances.aside(0.13f)
                         + car.up() * chances.between(0.03f, 0.14f);
        birth.velocity = car.velocity * (carried * chances.between(0.6f, 1.2f))
                         + outward * chances.between(-1.6f, 2.6f)
                         + car.up() * chances.between(0.2f, 1.3f);
        birth.lifetime =
            chances.between(0.8f, 2.2f) * std::lerp(0.55f, 1.f, strength);
        birth.opacity = strength;
        birth.size = std::lerp(0.6f, 1.f, strength);
        smokeStream.births.add(birth);
    };

    // Spread evenly along the way the tyre went, so the trail has no gaps.
    auto trail = [&](float rate, float strength, float carried)
    {
        auto count = chances.countOf(stretch.perTick(rate));

        for (int i = 0; i < count; ++i)
            puff((static_cast<float>(i) + chances.next())
                     / static_cast<float>(count),
                 strength,
                 carried);
    };

    trail(burningRate * burning,
          (isFront ? 1.f : 0.7f) * (0.35f + 0.65f * burning),
          isFront ? 0.72f : 0.36f);
    trail(scrubbingRate * scrubbing, 0.2f * scrubbing, 0.4f);
}

// Dust and grit where the clean road ends, soil and grass past it.
void RaceEffects::raiseDust(const Stretch& stretch, const Race& race, int wheel)
{
    constexpr auto nearEdge = 0.7f;
    const auto& car = stretch.to;
    const auto& tyre = car.wheels[wheel];
    auto across = stretch.shape.hubOf(wheel).x;
    auto pastEdge =
        race.getTrack().at(car.distance, car.lateral + across).pastEdge();

    if (pastEdge < -nearEdge)
        return;

    auto fast = smoothStep(8.f, 45.f, car.speed);
    auto edge = smoothStep(-nearEdge, 0.2f, pastEdge);
    auto dustRate = (tyre.offRoad  ? 190.f
                     : tyre.onKerb ? 150.f
                                   : 70.f * edge)
                    * fast;
    auto bitRate = (tyre.offRoad ? 260.f : tyre.onKerb ? 130.f : 16.f * edge) * fast;
    auto strength = tyre.offRoad ? 0.9f : tyre.onKerb ? 0.4f : 0.2f * edge;
    auto chances = stretch.chancesOf(1, wheel);

    auto thrownFrom = [&](float share)
    {
        return mixed(stretch.from.wheels[wheel].contact, tyre.contact, share)
               + car.forward() * chances.between(-0.35f, -0.1f)
               + car.left() * chances.aside(0.15f);
    };

    for (auto left = chances.countOf(stretch.perTick(dustRate)); left > 0; --left)
    {
        auto share = chances.next();
        auto birth = stretch.birthAt(share, chances);
        birth.position =
            thrownFrom(share) + car.up() * chances.between(0.02f, 0.12f);
        birth.velocity = car.velocity * chances.between(0.2f, 0.5f)
                         + car.left() * chances.aside(1.2f)
                         + car.up() * chances.between(0.3f, 1.6f);
        birth.lifetime = chances.between(0.7f, 1.7f);
        birth.opacity = strength;
        birth.size = chances.between(0.7f, 1.1f);
        dustStream.births.add(birth);
    }

    for (auto left = chances.countOf(stretch.perTick(bitRate)); left > 0; --left)
    {
        auto share = chances.next();
        auto birth = stretch.birthAt(share, chances);
        auto height = chances.next();
        birth.position = thrownFrom(share) + car.up() * (0.02f + 0.1f * height);
        birth.velocity = car.velocity * chances.between(0.45f, 0.95f)
                         + car.left() * chances.aside(1.6f)
                         + car.up() * (0.5f + 4.f * height * height);
        birth.lifetime = chances.between(0.7f, 1.4f);
        birth.size = chances.between(0.5f, 1.2f);
        birth.ground = roadUnder(car);
        vergeStream.births.add(birth);
    }
}

void RaceEffects::flingMarbles(const Stretch& stretch, int wheel)
{
    const auto& car = stretch.to;
    const auto& tyre = car.wheels[wheel];
    auto fast = smoothStep(12.f, 45.f, car.speed);
    auto rate = 16.f * fast + 110.f * smoothStep(0.12f, 0.7f, tyre.slip);
    auto chances = stretch.chancesOf(2, wheel);

    for (auto left = chances.countOf(stretch.perTick(rate)); left > 0; --left)
    {
        auto share = chances.next();
        auto birth = stretch.birthAt(share, chances);
        auto height = chances.next();
        birth.position =
            mixed(stretch.from.wheels[wheel].contact, tyre.contact, share)
            + car.forward() * chances.between(-0.32f, -0.15f)
            + car.left() * chances.aside(0.14f)
            + car.up() * (0.02f + 0.14f * height);
        birth.velocity = car.velocity * chances.between(0.5f, 0.95f)
                         + car.left() * chances.aside(0.8f)
                         + car.up() * (0.3f + 2.2f * height * height);
        birth.lifetime = chances.between(0.4f, 0.9f);
        birth.size = chances.between(0.5f, 1.3f);
        birth.ground = roadUnder(car);
        marbleStream.births.add(birth);
    }
}

// The floor scrapes in bursts: a skid block bites, throws a sheaf of sparks
// back and lets go.
void RaceEffects::spark(const Stretch& stretch)
{
    constexpr auto burstTicks = 4;
    constexpr auto fullRate = 2600.f;
    const auto& car = stretch.to;
    const auto& skids = stretch.shape.skidPoints;
    auto pressed = smoothStep(0.12f, 0.8f, car.underbodyContact);

    if (pressed <= 0.f || skids.empty())
        return;

    auto burst =
        Chances {stretch.tick / burstTicks, stretch.car * 16 + 15, 3}.next();
    auto chances = stretch.chancesOf(4);
    auto rate = fullRate * pressed * smoothStep(0.35f, 1.f, burst);
    auto biting = static_cast<int>(burst * 977.f) % static_cast<int>(skids.size());

    for (auto left = chances.countOf(stretch.perTick(rate)); left > 0; --left)
    {
        auto share = chances.next();
        auto birth = stretch.birthAt(share, chances);
        auto bitesElsewhere = chances.next() < 0.2f;
        auto skid = bitesElsewhere ? static_cast<int>(chances.next() * skids.size())
                                   : biting;
        auto point = Vec3 {skids[skid].x, 0.015f, skids[skid].z};
        auto from = stretch.from.position + stretch.from.rotation * point;
        auto to = car.position + car.rotation * point;
        auto wildness = chances.next();
        birth.position = mixed(from, to, share) + car.left() * chances.aside(0.05f);
        birth.velocity =
            car.velocity * chances.between(0.5f, 0.92f)
            + car.left() * (chances.aside(1.f) * (0.6f + 2.6f * wildness))
            + car.up() * (0.2f + 3.4f * wildness * wildness);
        birth.lifetime = chances.between(0.18f, 0.95f);
        birth.brightness = chances.between(0.5f, 1.3f);
        birth.ground = roadUnder(car);
        sparkStream.births.add(birth);
    }
}

// Unburnt fuel lights in the pipe where a gear goes in or the driver lifts.
void RaceEffects::popExhausts(const Stretch& stretch)
{
    constexpr auto puffsPerPop = 9;
    const auto& before = stretch.from;
    const auto& car = stretch.to;
    auto shiftsUp = car.gear > before.gear && car.throttle > 0.5f;
    auto lifts = before.throttle >= 0.5f && car.throttle < 0.5f && car.speed > 35.f;

    if (!popsItsExhausts(stretch.car) || !(shiftsUp || lifts))
        return;

    auto chances = stretch.chancesOf(5);

    for (const auto& exhaust: stretch.shape.exhausts)
    {
        auto strength = chances.between(0.45f, 1.f);

        for (int puff = 0; puff < puffsPerPop; ++puff)
        {
            auto share = chances.next();
            auto birth = stretch.birthAt(share, chances);
            auto reach = chances.next();
            birth.position =
                mixed(before.bodyPoint(exhaust), car.bodyPoint(exhaust), share)
                - car.forward() * (0.04f + 0.24f * reach);
            birth.velocity = car.velocity - car.forward() * chances.between(1.f, 4.f)
                             + car.left() * chances.aside(0.4f)
                             + car.up() * chances.between(0.f, 0.8f);
            birth.lifetime = chances.between(0.04f, 0.12f);
            birth.size = strength * (1.1f - 0.5f * reach);
            birth.brightness = strength * (1.4f - reach);
            flameStream.births.add(birth);
        }
    }
}
} // namespace RacewayDemo
