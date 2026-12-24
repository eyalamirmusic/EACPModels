#pragma once

#include "ParticleSettings.h"

#include <functional>

namespace EACPModels::Blocks
{
// When an emitter's particles are born. Time goes in whole steps of a fixed
// length, whatever the frames' lengths, so the same time gives the same
// particles. Each has a serial, counted from 0 in order of birth.
class ParticleClock
{
public:
    static constexpr auto stepsPerSecond = 60;
    static constexpr auto stepSeconds = 1.f / static_cast<float>(stepsPerSecond);

    struct Step
    {
        std::uint32_t index = 0;
        // Those born by the end of the step before, and in this one.
        std::uint32_t firstBorn = 0;
        std::uint32_t numBorn = 0;
        // The first that may still be alive.
        std::uint32_t firstAlive = 0;
    };

    // Goes back to time 0 with nothing born.
    void restart();

    // Adds the frame's time and returns the steps it completed; oldest
    // first, only the last ones that particles still alive were born in.
    const Vector<Step>&
        advance(const ParticleSettings& settings, float seconds, float intensity);

    // The same with births of the caller's: it is asked, for every step in
    // order and by the time the step ends at, how many are born in it.
    using CountBirths = std::function<int(double stepEnd)>;
    const Vector<Step>& advance(float longestLifetime,
                                float seconds,
                                const CountBirths& countBirths);

    std::uint32_t getNumBorn() const { return born; }

    // The time since the last step ended.
    float getRemainder() const;

    std::uint32_t getFirstAlive() const { return firstAlive; }
    int getNumAlive() const { return static_cast<int>(born - firstAlive); }

private:
    Step takeStep(std::uint32_t numBorn, int stepsAlive);

    double time = 0.0;
    double emitted = 0.0;
    std::int64_t stepsTaken = 0;
    std::uint32_t born = 0;
    std::uint32_t firstAlive = 0;
    // How many had been born at the end of each of the last steps, the
    // oldest at stepsTaken % size.
    Vector<std::uint32_t> bornByStep;
    Vector<Step> steps;
};

// A particle's age within the step it is born in: births are spread evenly
// over it.
float particleAgeAtBirth(const ParticleClock::Step& step, std::uint32_t serial);
} // namespace EACPModels::Blocks
