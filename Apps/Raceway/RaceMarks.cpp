#include "RaceMarks.h"
#include "RaceTrack.h"

#include <EACPModels/Threads/Concurrently.h>

#include <algorithm>
#include <utility>

namespace RacewayDemo
{
namespace
{
using Blocks::SurfaceMarkMesh;
using Blocks::SurfaceMarkPoint;

constexpr auto momentsPerSecond = 90.0;
constexpr auto aboveRoad = 0.007f;
constexpr auto frontHalfWidth = 0.135f;
constexpr auto rearHalfWidth = 0.15f;

float darknessOf(const WheelState& tyre)
{
    if (tyre.offRoad)
        return 0.f;

    auto laid = smoothStep(0.14f, 0.64f, tyre.slip);
    return tyre.onKerb ? 0.6f * laid : laid;
}

SurfaceMarkPoint pointUnder(const CarState& car, int wheel, double seconds)
{
    const auto& tyre = car.wheels[wheel];
    auto halfWidth = wheel < 2 ? frontHalfWidth : rearHalfWidth;
    return {.position = tyre.contact + car.up() * aboveRoad,
            .halfWidth = car.left() * halfWidth,
            .strength = darknessOf(tyre),
            .seconds = static_cast<float>(seconds)};
}

// Strips from the first bare moment once around the lap, so none is cut where
// the lap starts again.
void addMarks(SurfaceMarkMesh& mesh,
              const Vector<RaceMoment>& moments,
              double momentSeconds,
              int car,
              int wheel)
{
    auto count = moments.size();
    auto pointAt = [&](int index)
    {
        return pointUnder(
            moments[index % count].cars[car], wheel, index * momentSeconds);
    };

    auto first = 0;

    while (first < count && pointAt(first).strength > 0.f)
        ++first;

    auto strip = Vector<SurfaceMarkPoint> {};

    for (int index = first; index <= first + count; ++index)
    {
        auto point = pointAt(index);
        auto isBare = point.strength <= 0.f;

        if (!isBare && strip.empty() && index > first)
            strip.add(pointAt(index - 1));

        if (!isBare || !strip.empty())
            strip.add(point);

        if (isBare)
        {
            mesh.addStrip({strip.data(), strip.size()});
            strip.clear();
        }
    }

    mesh.addStrip({strip.data(), strip.size()});
}
} // namespace

Blocks::SurfaceMarks layTyreMarks(const Race& race)
{
    auto lap = race.getLapSeconds();
    auto count = std::max(1, static_cast<int>(lap * momentsPerSecond + 0.5));
    auto momentSeconds = lap / count;
    auto moments = Vector<RaceMoment> {};
    moments.resize(count);
    forEachConcurrently(count,
                        [&](int index)
                        { moments[index] = race.raceAt(index * momentSeconds); });

    auto mesh = SurfaceMarkMesh {};

    for (int car = 0; car < race.getCarCount(); ++car)
        for (int wheel = 0; wheel < 4; ++wheel)
            addMarks(mesh, moments, momentSeconds, car, wheel);

    auto settings = Blocks::SurfaceMarkSettings {};
    settings.darkness = 0.75f;
    settings.loopSeconds = static_cast<float>(lap);
    settings.holdSeconds = 0.12f * settings.loopSeconds;
    settings.lifeSeconds = 0.97f * settings.loopSeconds;
    settings.feather = 0.3f;
    settings.grain = 0.55f;
    return Blocks::SurfaceMarks {std::move(mesh), settings};
}
} // namespace RacewayDemo
