#include "ParticleClock.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
// Frame lengths that add up to a whole step but for their rounding.
constexpr auto stepTolerance = 1e-3;
} // namespace

void ParticleClock::restart()
{
    time = 0.0;
    emitted = 0.0;
    stepsTaken = 0;
    born = 0;
    firstAlive = 0;
    bornByStep.clear();
    steps.clear();
}

ParticleClock::Step ParticleClock::takeStep(std::uint32_t numBorn, int stepsAlive)
{
    auto step = Step {};
    step.index = static_cast<std::uint32_t>(stepsTaken);
    step.firstBorn = born;
    step.numBorn = numBorn;
    born += numBorn;

    if (bornByStep.size() != stepsAlive)
    {
        auto alive = firstAlive;
        bornByStep.clear();
        bornByStep.resize(stepsAlive);

        for (auto& count: bornByStep)
            count = alive;
    }

    auto& oldest = bornByStep[static_cast<int>(stepsTaken % stepsAlive)];
    firstAlive = oldest;
    oldest = born;
    step.firstAlive = firstAlive;
    ++stepsTaken;
    return step;
}

const Vector<ParticleClock::Step>& ParticleClock::advance(
    const ParticleSettings& settings, float seconds, float intensity)
{
    auto perStep =
        particleRateWithin(settings) * std::clamp(intensity, 0.f, 1.f) * stepSeconds;

    return advance(settings.lifetime,
                   seconds,
                   [&](double)
                   {
                       emitted += perStep;
                       auto whole = static_cast<std::uint64_t>(emitted);
                       return static_cast<int>(static_cast<std::uint32_t>(whole)
                                               - born);
                   });
}

const Vector<ParticleClock::Step>& ParticleClock::advance(
    float longestLifetime, float seconds, const CountBirths& countBirths)
{
    steps.clear();
    time += std::max(seconds, 0.f);

    auto due = static_cast<std::int64_t>(time * stepsPerSecond + stepTolerance)
               - stepsTaken;
    auto stepsAlive =
        static_cast<int>(std::ceil(std::max(longestLifetime, 0.f) * stepsPerSecond))
        + 1;

    for (auto left = due; left > 0; --left)
    {
        auto stepEnd = static_cast<double>(stepsTaken + 1) / stepsPerSecond;
        auto numBorn = std::max(countBirths(stepEnd), 0);
        auto step = takeStep(static_cast<std::uint32_t>(numBorn), stepsAlive);

        if (left <= stepsAlive)
            steps.add(step);
    }

    return steps;
}

float ParticleClock::getRemainder() const
{
    auto sinceStep = time - static_cast<double>(stepsTaken) / stepsPerSecond;
    return static_cast<float>(std::max(sinceStep, 0.0));
}

float particleAgeAtBirth(const ParticleClock::Step& step, std::uint32_t serial)
{
    auto order = static_cast<float>(serial - step.firstBorn) + 0.5f;
    return (1.f - order / static_cast<float>(step.numBorn))
           * ParticleClock::stepSeconds;
}
} // namespace EACPModels::Blocks
