#include "MotionKeys.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels
{
namespace
{
constexpr auto shortestGap = 1e-6;

// A slope at a key, as weights of the keys on either side of it.
struct KeySlope
{
    float before = 0.f;
    float at = 0.f;
    float after = 0.f;
};

KeySlope slopeThrough(Span<const KeyPassage> passages, int key)
{
    auto last = static_cast<int>(passages.size()) - 1;

    if (key <= 0 || key >= last || passages[key].strike > 0.f)
        return {};

    auto gap =
        std::max(passages[key + 1].time - passages[key - 1].time, shortestGap);
    auto slope = passages[key].flow / static_cast<float>(gap);
    return {.before = -slope, .after = slope};
}

KeySlope slopeInto(Span<const KeyPassage> passages, int key)
{
    auto strike = passages[key].strike;

    if (key <= 0 || strike <= 0.f)
        return slopeThrough(passages, key);

    auto gap = std::max(passages[key].time - passages[key - 1].time, shortestGap);
    auto slope = strike / static_cast<float>(gap);
    return {.before = -slope, .at = slope};
}
} // namespace

KeyMix mixKeysAt(Span<const KeyPassage> passages, double time)
{
    auto last = static_cast<int>(passages.size()) - 1;

    if (last <= 0 || time <= passages[0].time)
        return {.weights = {1.f, 0.f, 0.f, 0.f}};

    if (time >= passages[last].time)
        return {.keys = {last, last, last, last}, .weights = {1.f, 0.f, 0.f, 0.f}};

    auto from = 0;

    while (passages[from + 1].time <= time)
        ++from;

    auto gap = std::max(passages[from + 1].time - passages[from].time, shortestGap);
    auto into = static_cast<float>((time - passages[from].time) / gap);
    auto squared = into * into;
    auto cubed = squared * into;
    auto seconds = static_cast<float>(gap);

    auto leaving = slopeThrough(passages, from);
    auto arriving = slopeInto(passages, from + 1);
    auto leavingShare = (cubed - 2.f * squared + into) * seconds;
    auto arrivingShare = (cubed - squared) * seconds;
    auto toShare = 3.f * squared - 2.f * cubed;

    return {
        .keys = {std::max(from - 1, 0), from, from + 1, std::min(from + 2, last)},
        .weights = {leaving.before * leavingShare,
                    1.f - toShare + leaving.at * leavingShare
                        + arriving.before * arrivingShare,
                    toShare + leaving.after * leavingShare
                        + arriving.at * arrivingShare,
                    arriving.after * arrivingShare}};
}

Vec3 ballisticArc(
    const Vec3& from, const Vec3& to, float seconds, float into, float gravity)
{
    auto duration = std::max(seconds, 1e-4f);
    auto position = from + (to - from) * (into / duration);
    position.y += 0.5f * gravity * into * (duration - into);
    return position;
}

Vec3 trailBehind(const std::function<Vec3(double)>& leader,
                 double time,
                 const FollowThrough& settings)
{
    constexpr auto samples = 24;
    constexpr auto decays = 4.f;

    auto damping = std::clamp(settings.damping, 0.05f, 0.99f);
    auto turning =
        2.f * std::numbers::pi_v<float> * std::max(settings.frequency, 0.01f);
    auto ringing = turning * std::sqrt(1.f - damping * damping);
    auto memory = decays / (damping * turning);
    auto sum = Vec3 {};
    auto total = 0.f;

    for (int i = 0; i < samples; ++i)
    {
        auto ago = memory * (static_cast<float>(i) + 0.5f) / samples;
        auto weight = std::exp(-damping * turning * ago) * std::sin(ringing * ago);
        sum = sum + leader(time - ago) * weight;
        total += weight;
    }

    return sum * (1.f / total) - leader(time);
}
} // namespace EACPModels
