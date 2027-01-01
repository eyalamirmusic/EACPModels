#include "TakeCatalogue.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>

namespace EACPModels
{
namespace
{
using eacp::Strings::format;

struct CatalogueLine
{
    float time = 0.f;
    std::string text;
};

std::string_view nameOfPath(StrikePath path)
{
    switch (path)
    {
        case StrikePath::Straight:
            return "straight";
        case StrikePath::Round:
            return "round";
        case StrikePath::Rising:
            return "rising";
        case StrikePath::Falling:
            break;
    }

    return "falling";
}

std::string describeStrike(const LimbStrike& strike)
{
    return format("{:6.2f}  {}  {:<10}  {:<8}  contact {:.2f}  reach {:5.2f}  "
                  "height {:.2f}  side {:5.2f}  peak {:4.1f} m/s  extended {:.2f}  "
                  "from {:.2f} back {:.2f}\n",
                  strike.peak,
                  strike.kind == StrikeKind::Strike ? "strike" : "sweep ",
                  nameOf(strike.limb),
                  nameOfPath(strike.path),
                  strike.contact,
                  strike.place.z,
                  strike.place.y,
                  strike.place.x,
                  strike.speed,
                  strike.extension,
                  strike.start,
                  strike.end);
}

std::string describeStill(const StillMoment& still)
{
    return format("{:6.2f}  still   until {:.2f}  upright {:.2f}  stance {:.2f}\n",
                  still.time.start,
                  still.time.end,
                  still.upright,
                  still.stanceWidth);
}

std::string describeGroundless(const GroundlessMoment& moment)
{
    return format("{:6.2f}  {}  until {:.2f}  pelvis {:.2f} to {:.2f}\n",
                  moment.time.start,
                  moment.kind == GroundlessKind::Low ? "low   " : "in air",
                  moment.time.end,
                  moment.lowestPelvis,
                  moment.highestPelvis);
}

// Those of a foot that only shifts where it stands run on as one.
Vector<TimeSpan> standingTimes(const TakeAnalysis& analysis, BodyLimb foot)
{
    constexpr auto shiftSeconds = 0.05f;

    auto result = Vector<TimeSpan> {};

    for (const auto& plant: analysis.planted)
    {
        if (plant.foot != foot)
            continue;

        if (!result.empty() && plant.time.start - result.back().end < shiftSeconds)
            result.back().end = plant.time.end;
        else
            result.add(plant.time);
    }

    return result;
}

std::string describePlants(const TakeAnalysis& analysis, BodyLimb foot)
{
    constexpr auto spansOnLine = 10;

    auto spans = std::string {};
    auto seconds = 0.f;
    auto times = standingTimes(analysis, foot);

    for (int i = 0; i < times.size(); ++i)
    {
        if (i > 0 && i % spansOnLine == 0)
            spans += "\n         ";

        spans += format(" {:.2f}-{:.2f}", times[i].start, times[i].end);
        seconds += times[i].getLength();
    }

    return format("  {} stands {:.0f}% of the time:{}\n",
                  nameOf(foot),
                  100.f * seconds / std::max(analysis.duration, 1e-3f),
                  spans);
}
} // namespace

std::string_view nameOf(BodyLimb limb)
{
    switch (limb)
    {
        case BodyLimb::LeftHand:
            return "left hand";
        case BodyLimb::RightHand:
            return "right hand";
        case BodyLimb::LeftFoot:
            return "left foot";
        case BodyLimb::RightFoot:
            break;
    }

    return "right foot";
}

std::string describeTake(std::string_view name, const TakeAnalysis& analysis)
{
    auto lines = Vector<CatalogueLine> {};

    for (const auto& strike: analysis.strikes)
        lines.add({strike.peak, describeStrike(strike)});

    for (const auto& still: analysis.still)
        lines.add({still.time.start, describeStill(still)});

    for (const auto& moment: analysis.groundless)
        lines.add({moment.time.start, describeGroundless(moment)});

    std::stable_sort(lines.begin(),
                     lines.end(),
                     [](const CatalogueLine& a, const CatalogueLine& b)
                     { return a.time < b.time; });

    auto result = format("{}: {:.2f} s, travels {:.2f} m, ends {:.2f} m from its "
                         "start, pelvis {:.2f} to {:.2f} m\n",
                         name,
                         analysis.duration,
                         analysis.distanceTravelled,
                         analysis.distanceMoved,
                         analysis.lowestPelvis,
                         analysis.highestPelvis);

    for (const auto& line: lines)
        result += line.text;

    return result + describePlants(analysis, BodyLimb::LeftFoot)
           + describePlants(analysis, BodyLimb::RightFoot);
}
} // namespace EACPModels
