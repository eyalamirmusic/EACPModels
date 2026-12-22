#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;

namespace ParticleTests
{
namespace
{
struct Births
{
    std::uint32_t total = 0;
    std::uint32_t firstAlive = 0;
    int alive = 0;
    float remainder = 0.f;

    bool operator==(const Births&) const = default;
};

Births runClock(const ParticleSettings& settings,
                int frames,
                float frameSeconds,
                float intensity = 1.f)
{
    auto clock = ParticleClock {};
    auto births = Births {};

    for (int i = 0; i < frames; ++i)
        for (const auto& step: clock.advance(settings, frameSeconds, intensity))
            births.total = step.firstBorn + step.numBorn;

    births.firstAlive = clock.getFirstAlive();
    births.alive = clock.getNumAlive();
    births.remainder = std::round(clock.getRemainder() * 1000.f);
    return births;
}

Vector<ParticleArea> poolAndStep()
{
    return {ParticleArea {{2.f, 0.f, -3.f}, {3.f, 0.f, 2.f}},
            ParticleArea {{-4.f, 0.5f, 1.f}, {1.f, 0.f, 1.f}}};
}

bool isWithin(const Vec3& place, const ParticleArea& area)
{
    auto apart = place - area.centre;
    constexpr auto rounding = 1e-4f;
    return std::abs(apart.x) <= area.halfExtent.x + rounding
           && std::abs(apart.y) <= area.halfExtent.y + rounding
           && std::abs(apart.z) <= area.halfExtent.z + rounding;
}
} // namespace

auto tFrames = test("Particles/birthsDoNotDependOnFrameLength") = []
{
    auto settings = ParticleSettings {};
    settings.rate = 137.f;
    settings.lifetime = 1.3f;

    auto inShortFrames = runClock(settings, 1440, 1.f / 144.f);
    check(runClock(settings, 300, 1.f / 30.f) == inShortFrames, "at 30 a second");
    check(runClock(settings, 600, 1.f / 60.f) == inShortFrames, "at 60 a second");
    check(runClock(settings, 1, 10.f) == inShortFrames, "in one go");
    check(std::abs(static_cast<int>(inShortFrames.total) - 1370) <= 1);
};

auto tCapacity = test("Particles/aliveNeverPassesTheCapacity") = []
{
    auto settings = ParticleSettings {};
    settings.capacity = 200;
    settings.rate = 5000.f;
    settings.lifetime = 1.f;

    auto births = runClock(settings, 600, 1.f / 60.f);
    check(births.alive <= settings.capacity);
    check(births.alive > settings.capacity / 2);
};

auto tIntensity = test("Particles/noIntensityBearsNothingAndWhatFlewDiesOut") = []
{
    auto settings = ParticleSettings {};
    settings.rate = 300.f;
    settings.lifetime = 0.5f;
    check(runClock(settings, 300, 1.f / 60.f, 0.f).total == 0u);

    auto clock = ParticleClock {};
    clock.advance(settings, 2.f, 1.f);
    check(clock.getNumAlive() > 100);
    clock.advance(settings, 1.f, 0.f);
    check(clock.getNumAlive() == 0);
};

auto tHits = test("Particles/rainHitsFallOnTheirSurfacesAtTheirRate") = []
{
    auto surfaces = poolAndStep();
    auto splashes = splashParticles(surfaces, 10.f);
    auto hits = RainHits {splashes};
    constexpr auto seconds = 20;
    auto onPool = 0;
    auto onStep = 0;
    auto astray = 0;
    auto middle = Vec3 {};

    for (int i = 0; i < seconds * 60; ++i)
        for (const auto& hit: hits.advance(1.f / 60.f, 0.5f))
        {
            auto pool = isWithin(hit.position, surfaces[0]);
            auto step = isWithin(hit.position, surfaces[1]);
            onPool += pool ? 1 : 0;
            onStep += step ? 1 : 0;
            astray += pool || step ? 0 : 1;
            middle += pool ? hit.position : Vec3 {};
            check(hit.radius > 0.f && hit.strength >= 0.4f && hit.strength <= 1.f);
        }

    check(astray == 0);
    auto expectedOnPool = 24.f * 10.f * 0.5f * seconds;
    auto expectedOnStep = 4.f * 10.f * 0.5f * seconds;
    check(std::abs(static_cast<float>(onPool) - expectedOnPool)
              < expectedOnPool * 0.06f,
          eacp::Strings::format(
              "{} on the pool, {} expected", onPool, expectedOnPool));
    check(std::abs(static_cast<float>(onStep) - expectedOnStep)
              < expectedOnStep * 0.15f,
          eacp::Strings::format(
              "{} on the step, {} expected", onStep, expectedOnStep));

    middle = middle / static_cast<float>(onPool);
    check(length(middle - surfaces[0].centre) < 0.15f, "spread evenly");
};

auto tHitsSeed = test("Particles/theSeedDecidesWhereRainHits") = []
{
    auto splashes = splashParticles(poolAndStep());
    auto first = RainHits {splashes};
    auto again = RainHits {splashes};
    splashes.seed = 99;
    auto other = RainHits {splashes};

    auto hits = first.advance(0.25f);
    auto sameHits = again.advance(0.25f);
    auto otherHits = other.advance(0.25f);
    check(!hits.empty() && hits.size() == sameHits.size());

    auto apart = 0.f;
    auto apartFromOther = 0.f;

    for (int i = 0; i < hits.size(); ++i)
    {
        apart += length(hits[i].position - sameHits[i].position);
        apartFromOther += length(hits[i].position - otherHits[i].position);
    }

    check(apart == 0.f);
    check(apartFromOther > static_cast<float>(hits.size()) * 0.5f);

    check(first.advance(1.f, 0.f).empty(), "no rain, no hits");
};

auto tPresets = test("Particles/presetsHaveRoomForTheirRate") = []
{
    auto area = ParticleArea {{}, {3.f, 0.2f, 3.f}};

    for (const auto& settings: {rainParticles(),
                                splashParticles({area}),
                                mistParticles(area),
                                fireflyParticles(area),
                                leafParticles(area, 0.f),
                                emberParticles({area}),
                                waterfallMistParticles(area),
                                waterfallDropletParticles(area)})
    {
        check(particleRateWithin(settings) == settings.rate);
        check(settings.areas.size() <= maxParticleAreas);

        auto thinned =
            withParticleDensity(settings, particleDensityFor(ParticleQuality::Low));
        check(std::abs(particleRateWithin(thinned) - settings.rate * 0.25f)
              < settings.rate * 0.01f);
        check(thinned.capacity <= settings.capacity / 4 + 1);
    }
};
} // namespace ParticleTests
