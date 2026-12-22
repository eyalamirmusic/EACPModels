#pragma once

#include <EACPModels/Common.h>

#include <algorithm>
#include <cmath>

// Smooth curves through keys that repeat after loopSeconds: each key has a
// `seconds` in [0, loopSeconds), ascending, and the last leads back into the
// first.
namespace SunkenTempleDemo
{
using namespace EACPModels;

inline constexpr auto loopSeconds = 60.f;

inline float wrapToLoop(float seconds)
{
    auto wrapped = std::fmod(seconds, loopSeconds);
    return wrapped < 0.f ? wrapped + loopSeconds : wrapped;
}

// The span of keys a time falls in, the keys either side of it, and their
// distances in seconds.
struct LoopSpan
{
    int before = 0;
    int start = 0;
    int end = 0;
    int after = 0;
    float secondsBefore = 1.f;
    float seconds = 1.f;
    float secondsAfter = 1.f;
    // Where in the span, 0 to 1.
    float share = 0.f;
};

template <typename Keys>
LoopSpan findLoopSpan(const Keys& keys, float atSeconds)
{
    auto count = static_cast<int>(keys.size());
    auto time = wrapToLoop(atSeconds);
    auto span = LoopSpan {};
    span.start = count - 1;

    for (int i = 0; i < count; ++i)
        if (keys[i].seconds <= time)
            span.start = i;

    auto wrapIndex = [&](int index) { return (index + count) % count; };
    auto secondsBetween = [&](int first, int second)
    {
        auto gap = wrapToLoop(keys[second].seconds - keys[first].seconds);
        return gap > 0.f ? gap : loopSeconds;
    };

    span.before = wrapIndex(span.start - 1);
    span.end = wrapIndex(span.start + 1);
    span.after = wrapIndex(span.start + 2);
    span.secondsBefore = secondsBetween(span.before, span.start);
    span.seconds = secondsBetween(span.start, span.end);
    span.secondsAfter = secondsBetween(span.end, span.after);
    span.share = wrapToLoop(time - keys[span.start].seconds) / span.seconds;
    return span;
}

template <typename Value>
Value hermite(const Value& start,
              const Value& startRate,
              const Value& end,
              const Value& endRate,
              float seconds,
              float share)
{
    auto t = share;
    auto t2 = t * t;
    auto t3 = t2 * t;
    return start * (2.f * t3 - 3.f * t2 + 1.f)
           + startRate * ((t3 - 2.f * t2 + t) * seconds)
           + end * (3.f * t2 - 2.f * t3) + endRate * ((t3 - t2) * seconds);
}

// The rate of change through a key: its neighbours' slopes, the nearer
// neighbour counting for more.
template <typename Value>
Value flowingRate(const Value& slopeIn,
                  float secondsIn,
                  const Value& slopeOut,
                  float secondsOut)
{
    return (slopeIn * secondsOut + slopeOut * secondsIn)
           * (1.f / (secondsIn + secondsOut));
}

// The same held back so that the curve never passes a key's value on its way
// to it: none at a peak or a trough.
inline float
    restrainedRate(float slopeIn, float secondsIn, float slopeOut, float secondsOut)
{
    if (slopeIn * slopeOut <= 0.f)
        return 0.f;

    auto rate = flowingRate(slopeIn, secondsIn, slopeOut, secondsOut);
    auto limit = 3.f * std::min(std::abs(slopeIn), std::abs(slopeOut));
    return std::clamp(rate, -limit, limit);
}

// A flowing curve through the keys' values, which may overshoot them: for
// the camera.
template <typename Keys, typename Value>
Value flowThrough(const Keys& keys,
                  const LoopSpan& span,
                  Value Keys::value_type::* member)
{
    auto v0 = keys[span.before].*member;
    auto v1 = keys[span.start].*member;
    auto v2 = keys[span.end].*member;
    auto v3 = keys[span.after].*member;
    auto slopeIn = (v1 - v0) * (1.f / span.secondsBefore);
    auto slope = (v2 - v1) * (1.f / span.seconds);
    auto slopeOut = (v3 - v2) * (1.f / span.secondsAfter);

    return hermite(v1,
                   flowingRate(slopeIn, span.secondsBefore, slope, span.seconds),
                   v2,
                   flowingRate(slope, span.seconds, slopeOut, span.secondsAfter),
                   span.seconds,
                   span.share);
}

// A curve that stays between the keys' values: for the weather.
template <typename Keys>
float easeThrough(const Keys& keys,
                  const LoopSpan& span,
                  float Keys::value_type::* member)
{
    auto v0 = keys[span.before].*member;
    auto v1 = keys[span.start].*member;
    auto v2 = keys[span.end].*member;
    auto v3 = keys[span.after].*member;
    auto slopeIn = (v1 - v0) / span.secondsBefore;
    auto slope = (v2 - v1) / span.seconds;
    auto slopeOut = (v3 - v2) / span.secondsAfter;

    return hermite(v1,
                   restrainedRate(slopeIn, span.secondsBefore, slope, span.seconds),
                   v2,
                   restrainedRate(slope, span.seconds, slopeOut, span.secondsAfter),
                   span.seconds,
                   span.share);
}
} // namespace SunkenTempleDemo
