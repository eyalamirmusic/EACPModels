#include "TravellingClip.h"

#include "BoneTurns.h"
#include "FootHolds.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto shortestLoop = 0.5f;
// A longer one would end as a walk's standing foot already rolls off the ground.
constexpr auto longestLoopFade = 0.25f;
constexpr auto shortestLoopFade = 0.15f;
// How far into the second round the third one takes its place, by when nothing of
// the first round is left.
constexpr auto roundLead = 1.f;

std::optional<TimeSpan> loopWithin(const std::optional<TimeSpan>& wanted,
                                   float duration)
{
    if (!wanted)
        return {};

    auto loop = TimeSpan {.start = std::clamp(wanted->start, 0.f, duration),
                          .end = std::clamp(wanted->end, 0.f, duration)};

    if (loop.getLength() < shortestLoop)
        return {};

    return loop;
}
} // namespace

TravellingClip::TravellingClip(const Model& library,
                               int animationIndex,
                               const BodyFit& fitToUse,
                               std::optional<TimeSpan> loopToPlay)
    : animation(animationIndex)
    , take(library, animationIndex)
    , analysis(analyseTake(take))
    , loop(loopWithin(loopToPlay, take.getDuration()))
    , performance(fitToUse)
{
    layOut();
    held.emplace(performance, analysePerformance(performance));
}

void TravellingClip::layOut()
{
    auto phrase = TakePhrase {.take = &take,
                              .analysis = &analysis,
                              .from = 0.f,
                              .to = loop ? loop->end : take.getDuration()};
    performance.add(phrase);

    if (!loop)
        return;

    auto seconds = loop->getLength();
    auto sets = performance.at(loop->start).footing;
    auto round = roundTravel();
    auto lead = std::min(roundLead, seconds);

    phrase.from = loop->start;
    phrase.fade = std::clamp(take.getDuration() - loop->end,
                             shortestLoopFade,
                             std::min(longestLoopFade, 0.5f * seconds));

    for (int i = 1; i <= 2; ++i)
    {
        phrase.start = loop->end + seconds * static_cast<float>(i - 1);
        phrase.mark =
            Footing {.position = sets.position + round * static_cast<float>(i),
                     .heading = sets.heading};
        phrase.to = i == 1 ? loop->end : loop->start + lead + 1.f;
        phrase.to = std::min(phrase.to, loop->end);
        performance.add(phrase);
    }

    wrapsAt = loop->end + seconds + lead;

    constexpr auto samples = 64;

    for (int i = 0; i < samples; ++i)
    {
        auto share = static_cast<float>(i) / static_cast<float>(samples);
        course += performance.at(wrapsAt - seconds * share).footing.heading
                  / static_cast<float>(samples);
    }

    constexpr auto shortestWay = 0.3f;
    constexpr auto mostAstray = 0.35f;
    auto astray = nearestAngle(std::atan2(round.x, round.z) - course);

    if (length(round) > shortestWay && std::abs(astray) < mostAstray)
        course += astray;
}

// Each round sets out from under the feet that the last one left on the ground, so
// that they need not step to where the next one has them.
Vec3 TravellingClip::roundTravel() const
{
    auto standsAt = [&](BodyLimb foot, float time)
    {
        return std::any_of(
            analysis.planted.begin(),
            analysis.planted.end(),
            [&](const PlantedFoot& plant)
            { return plant.foot == foot && plant.time.contains(time); });
    };

    auto travel = Vec3 {};
    auto standing = 0;

    for (auto foot: bothFeet)
    {
        if (!standsAt(foot, loop->start) || !standsAt(foot, loop->end))
            continue;

        auto ball = performance.getFit().ballOf(foot);
        travel += performance.placeAt(loop->end, ball)
                  - performance.placeAt(loop->start, ball);
        ++standing;
    }

    if (standing == 0)
        travel = footingAt(loop->end).position - footingAt(loop->start).position;
    else
        travel = travel * (1.f / static_cast<float>(standing));

    travel.y = 0.f;
    return travel;
}

Vec3 TravellingClip::velocityAt(float time) const
{
    constexpr auto apart = 0.05f;
    return (footingAt(time + apart).position - footingAt(time).position)
           * (1.f / apart);
}

float TravellingClip::courseAt(float time) const
{
    return loop ? course : footingAt(time).heading;
}

const FootHold* TravellingClip::holdAt(int foot, float time) const
{
    auto within = loop ? time : std::min(time, getDuration());

    for (const auto& hold: held->holdsOf(bothFeet[foot]))
    {
        if (hold.time.contains(within))
            return &hold;
    }

    return nullptr;
}

TravellingClip::Round TravellingClip::wrapped(float time) const
{
    auto result = Round {.time = time};

    if (!loop)
        return result;

    auto seconds = loop->getLength();
    auto round = footingAt(wrapsAt).position - footingAt(wrapsAt - seconds).position;

    while (result.time >= wrapsAt)
    {
        result.time -= seconds;
        result.travelled += round;
    }

    return result;
}
} // namespace EACPModels
