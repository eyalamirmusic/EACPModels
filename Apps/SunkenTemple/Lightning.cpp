#include "Lightning.h"

namespace SunkenTempleDemo
{
namespace
{
struct Strike
{
    float seconds;
    // Where the bolt lands, and where its light comes from: behind the shrine
    // to shine on the wet stone, or from the side to throw long shadows over
    // the courtyard.
    Vec2 place;
    float lightAzimuth;
    float lightElevation;
    float height;
    float radiance;
    float strength;
    float seed;
};

// The second lands right behind the guardian's crown, in front of the trees;
// the others far off, in the gap between them.
constexpr auto strikes = Array<Strike, 3> {
    Strike {27.8f, {36.f, -176.f}, 62.f, 38.f, 130.f, 24.f, 0.75f, 3.7f},
    Strike {30.6f, {2.6f, -13.9f}, 84.f, 40.f, 40.f, 7.f, 1.f, 11.6f},
    Strike {33.4f, {-19.f, -160.f}, 78.f, 42.f, 130.f, 24.f, 0.7f, 14.9f}};

// The first stroke, then the brighter return.
constexpr auto returnSeconds = 0.17f;
constexpr auto flickerSeconds = 0.62f;
constexpr auto exposureHeldSeconds = 0.9f;

float strokeAt(float seconds, float decay)
{
    constexpr auto rise = 0.018f;

    if (seconds < 0.f)
        return 0.f;

    return std::min(seconds / rise + 0.4f, 1.f)
           * std::exp(-std::max(seconds - rise, 0.f) / decay);
}

float flickerAt(float seconds)
{
    if (seconds < 0.f || seconds > flickerSeconds)
        return 0.f;

    auto closing = std::min((flickerSeconds - seconds) / 0.1f, 1.f);
    return std::max(strokeAt(seconds, 0.045f) * 0.7f,
                    strokeAt(seconds - returnSeconds, 0.12f))
           * closing;
}
} // namespace

LightningMoment lightningAt(float seconds)
{
    auto moment = LightningMoment {};

    for (const auto& strike: strikes)
    {
        auto since = wrapToLoop(seconds) - strike.seconds;

        if (since < 0.f || since > exposureHeldSeconds)
            continue;

        moment.flash = flickerAt(since) * strike.strength;
        moment.isStriking = true;
        moment.towardLight =
            towardAzimuth(strike.lightAzimuth, strike.lightElevation);
        moment.place = strike.place;
        moment.height = strike.height;
        moment.radiance = strike.radiance;
        moment.seed = strike.seed;
    }

    return moment;
}
} // namespace SunkenTempleDemo
