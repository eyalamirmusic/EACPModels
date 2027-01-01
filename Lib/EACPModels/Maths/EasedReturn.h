#pragma once

#include "../Common.h"

#include <algorithm>

namespace EACPModels
{
// An offset that is gone after `duration` seconds, starting and ending without
// a jerk. It goes on at the speed it had at first and loses that within
// `carriedFor` seconds, however long the whole of it takes.
struct EasedReturn
{
    Vec3 at(float elapsed, float duration) const
    {
        if (elapsed >= duration)
            return {};

        auto t = std::max(elapsed / duration, 0.f);
        auto left = 1.f - t * t * t * (10.f - 15.f * t + 6.f * t * t);
        return offset * left + velocity * carriedAt(elapsed, duration);
    }

    Vec3 offset {};
    Vec3 velocity {};
    float carriedFor = 0.2f;

private:
    float carriedAt(float elapsed, float duration) const
    {
        auto span = std::min(carriedFor, duration);
        if (elapsed >= span || elapsed <= 0.f)
            return 0.f;

        auto t = elapsed / span;
        return span * (t - t * t * t * (6.f - 8.f * t + 3.f * t * t));
    }
};
} // namespace EACPModels
