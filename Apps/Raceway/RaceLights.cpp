#include "RaceLights.h"

#include <algorithm>
#include <cmath>

namespace RacewayDemo
{
namespace
{
constexpr auto furthestLit = 160.f;

struct NearCar
{
    int car = 0;
    float distance = 0.f;
};

// The nearest first, and one more than wanted where there is one.
Vector<NearCar> nearestCars(const RaceMoment& moment, const Vec3& eye)
{
    auto cars = Vector<NearCar> {};

    for (int car = 0; car < moment.cars.size(); ++car)
        cars.add({car, length(moment.cars[car].position - eye)});

    std::sort(cars.begin(),
              cars.end(),
              [](const NearCar& a, const NearCar& b)
              { return a.distance < b.distance; });
    return cars;
}

Vec3 bodyDirection(const CarState& car, const Vec3& direction)
{
    return normalize(car.bodyPoint(direction) - car.bodyPoint({}));
}

// The middle of the front, just ahead of the glass so the car's own nose
// stays dark.
Vec3 beamOrigin(const CarShape& shape)
{
    auto origin = Vec3 {0.f, 0.62f, 0.5f * shape.length};

    if (shape.headlamps.empty())
        return origin;

    origin = {0.f, 0.f, shape.headlamps[0].z};

    for (const auto& lamp: shape.headlamps)
    {
        origin.y += lamp.y / static_cast<float>(shape.headlamps.size());
        origin.z = std::max(origin.z, lamp.z);
    }

    return origin + Vec3 {0.f, 0.f, 0.12f};
}

PunctualLight lampOf(const CarState& car, const Vec3& place, const Vec3& direction)
{
    auto light = PunctualLight {};
    light.type = LightType::Spot;
    light.position = car.bodyPoint(place);
    light.direction = bodyDirection(car, direction);
    light.castsShadows = false;
    return light;
}

// Dipped, as it has no shadow: it ends below the glass of a car close ahead.
PunctualLight headBeam(const CarState& car, const CarShape& shape, float share)
{
    auto light = lampOf(car, beamOrigin(shape), {0.f, -0.15f, 1.f});
    light.colour = {0.86f, 0.93f, 1.f};
    light.intensity = 28.f * share;
    light.range = 40.f;
    light.innerConeAngle = 0.f;
    light.outerConeAngle = 0.25f;
    return light;
}

PunctualLight brakeGlow(const CarState& car, const CarShape& shape, float share)
{
    constexpr auto runningShare = 0.12f;
    auto braking = std::clamp(car.brake * 8.f, 0.f, 1.f);
    auto light =
        lampOf(car, {0.f, 0.8f, -0.5f * shape.length - 0.12f}, {0.f, -0.45f, -1.f});
    light.colour = {1.f, 0.03f, 0.015f};
    light.intensity = 5.f * std::lerp(runningShare, 1.f, braking) * share;
    light.range = 9.f;
    light.innerConeAngle = 0.5f;
    light.outerConeAngle = 1.35f;
    return light;
}
} // namespace

CarLights::CarLights(const GpuModel& model, RaceQuality quality)
    : others(model.lights)
    , litCars(quality == RaceQuality::Performance ? 2 : 4)
{
}

void CarLights::apply(GpuModel& model,
                      const Race& race,
                      const RaceMoment& moment,
                      const Vec3& eye) const
{
    auto lights = others;
    auto cars = nearestCars(moment, eye);
    auto reach = litCars < cars.size()
                     ? std::min(cars[litCars].distance, furthestLit)
                     : furthestLit;

    for (int i = 0; i < std::min(litCars, cars.size()); ++i)
    {
        auto share =
            std::clamp((reach - cars[i].distance) / (0.2f * reach), 0.f, 1.f);

        if (share <= 0.f)
            continue;

        const auto& car = moment.cars[cars[i].car];
        const auto& shape = race.getShape(cars[i].car);
        lights.add(headBeam(car, shape, share));
        lights.add(brakeGlow(car, shape, share));
    }

    replaceLights(model, lights);
}
} // namespace RacewayDemo
