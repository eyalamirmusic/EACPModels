#include "FightClock.h"

#include <cmath>
#include <numbers>

namespace OverclockDemo
{
namespace
{
struct CircuitVisit
{
    double opens = 0.0;
    double opened = 0.0;
    double closes = 0.0;
    double closed = 0.0;
};

constexpr auto circuitVisits = std::array {CircuitVisit {20.0, 22.8, 32.6, 35.0},
                                           CircuitVisit {53.2, 55.2, 65.8, 68.2},
                                           CircuitVisit {70.95, 72.0, 73.2, 74.2},
                                           CircuitVisit {75.8, 76.85, 78.1, 79.1},
                                           CircuitVisit {81.0, 82.0, 82.7, 83.9}};

// Slow past the fighters, then away: most of the covering radius is sky.
float growthBetween(double from, double to, double seconds)
{
    constexpr auto steepness = 3.0;
    return static_cast<float>(std::pow((seconds - from) / (to - from), steepness));
}
} // namespace

double loopTime(double seconds)
{
    auto within = std::fmod(seconds, loopSeconds);
    return within < 0.0 ? within + loopSeconds : within;
}

float loopWave(double seconds, int turns, float phase)
{
    auto angle = 2.0 * std::numbers::pi * turns * seconds / loopSeconds;
    return static_cast<float>(std::sin(angle + phase));
}

const TimeCurve& actionCurve()
{
    static const auto curve =
        TimeCurve {loopSeconds, {{.start = 54.0, .end = 68.0, .rate = 0.25}}, 0.8};
    return curve;
}

CircuitWipe circuitWipeAt(double seconds)
{
    auto time = loopTime(seconds);

    for (const auto& visit: circuitVisits)
    {
        if (time < visit.opens || time >= visit.closed)
            continue;

        if (time < visit.opened)
            return {.reach = growthBetween(visit.opens, visit.opened, time)};

        if (time < visit.closes)
            return {.reach = 1.f};

        return {.reach = growthBetween(visit.closes, visit.closed, time),
                .streetInside = true};
    }

    return {};
}
} // namespace OverclockDemo
