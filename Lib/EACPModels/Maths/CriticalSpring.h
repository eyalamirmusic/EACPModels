#pragma once

#include <cmath>

namespace EACPModels
{
// A value that chases a target without overshooting it from rest: a critically
// damped spring that settles in about smoothTime seconds. Each step solves the
// spring exactly for a target held over that step, so one long step lands
// where many short ones do, whatever the frame rate.
struct CriticalSpring
{
    float value = 0.f;
    float velocity = 0.f;

    void step(float target, float smoothTime, float seconds)
    {
        if (seconds <= 0.f)
            return;

        if (smoothTime <= 0.f)
        {
            value = target;
            velocity = 0.f;
            return;
        }

        auto omega = 2.f / smoothTime;
        auto offset = value - target;
        auto slope = velocity + omega * offset;
        auto decay = std::exp(-omega * seconds);

        value = target + (offset + slope * seconds) * decay;
        velocity = (slope - omega * (offset + slope * seconds)) * decay;
    }

    void settle(float target)
    {
        value = target;
        velocity = 0.f;
    }
};
} // namespace EACPModels
