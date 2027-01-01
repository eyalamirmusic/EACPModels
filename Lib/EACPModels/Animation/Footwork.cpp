#include "Footwork.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels
{
namespace
{
Quat facing(float heading)
{
    return Quat::fromAxisAngle({0.f, 1.f, 0.f}, heading);
}

Footing standingAt(const Footing& body, const Vec3& home)
{
    return {.position = body.toWorld(home), .heading = body.heading};
}
} // namespace

Vec3 Footing::toWorld(const Vec3& local) const
{
    return position + facing(heading) * local;
}

Vec3 Footing::toLocal(const Vec3& world) const
{
    return facing(-heading) * (world - position);
}

Footing travelledFrom(const Footing& start,
                      const Footing& from,
                      const Footing& to,
                      float scale)
{
    return {.position = start.toWorld(from.toLocal(to.position) * scale),
            .heading = start.heading + to.heading - from.heading};
}

Vector<FootStep> evenSteps(double from, double to, double period, double swing)
{
    auto steps = Vector<FootStep> {};

    if (period <= 0.0)
        return steps;

    for (auto start = from; start + swing <= to; start += period)
        steps.add({.start = start, .end = start + swing});

    return steps;
}

FootPlant plantFootAt(const std::function<Footing(double)>& path,
                      const Vec3& home,
                      const Vector<FootStep>& steps,
                      double since,
                      double time)
{
    auto landingOf = [&](int step)
    {
        auto at = step < 0 ? since : steps[step].end + steps[step].ahead;
        return standingAt(path(at), home);
    };

    auto current = -1;

    while (current + 1 < steps.size() && steps[current + 1].start <= time)
        ++current;

    auto landing = landingOf(current);

    if (current < 0 || time >= steps[current].end)
        return {.footing = landing};

    const auto& step = steps[current];
    auto duration = std::max(step.end - step.start, 1e-6);
    auto into = static_cast<float>((time - step.start) / duration);
    auto across = into * into * (3.f - 2.f * into);
    auto swing = std::sin(std::numbers::pi_v<float> * into);
    auto leaving = landingOf(current - 1);

    auto footing =
        Footing {.position = lerp(leaving.position, landing.position, across),
                 .heading = std::lerp(leaving.heading, landing.heading, across)};
    footing.position.y += step.height * swing;
    return {.footing = footing, .swing = swing};
}
} // namespace EACPModels
