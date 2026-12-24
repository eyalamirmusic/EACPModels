#pragma once

#include "RaceScene.h"

namespace RacewayDemo
{
// The light the cars' lamps throw: the headlamps' beams on the road and the
// car ahead, and the brake lamps' red on the road behind. Only the cars nearest
// the eye have it, each fading out before another takes its place.
class CarLights
{
public:
    CarLights() = default;
    // Its other lights, as the sun, stay as the model has them now.
    CarLights(const GpuModel& model, RaceQuality quality);

    void apply(GpuModel& model,
               const Race& race,
               const RaceMoment& moment,
               const Vec3& eye) const;

private:
    Vector<PunctualLight> others;
    int litCars = 4;
};
} // namespace RacewayDemo
