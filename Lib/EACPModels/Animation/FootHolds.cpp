#include "FootHolds.h"

#include "BoneTurns.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
// Holds closer in time than this are one stance, or a step apart.
constexpr auto longestJoin = 0.12f;
constexpr auto unnoticedStep = 0.02f;
constexpr auto quickStep = 0.2f;

struct PlannedHold
{
    FootHold hold {};
    // The same stance as the hold before, on the other side of a loop's seam.
    bool goesOn = false;
};

struct PlannedStep
{
    int foot = 0;
    int from = 0;
    int to = 0;
    float middle = 0.f;
    float seconds = quickStep;
};

float acrossGround(const Vec3& from, const Vec3& to)
{
    return std::hypot(to.x - from.x, to.z - from.z);
}

Vec3 groundNormalAt(const GroundHeight& ground, const Vec3& place)
{
    constexpr auto around = 0.06f;
    constexpr auto steepest = 0.5f;

    auto slopeAlong = [&](const Vec3& way)
    {
        return (ground(place + way * around) - ground(place - way * around))
               / (2.f * around);
    };

    auto slope =
        Vec3 {slopeAlong({1.f, 0.f, 0.f}), 0.f, slopeAlong({0.f, 0.f, 1.f})};

    if (length(slope) > steepest)
        return {0.f, 1.f, 0.f};

    return normalize(Vec3 {-slope.x, 1.f, -slope.z});
}

class HoldPlanner
{
public:
    HoldPlanner(const Performance& performanceToRead,
                const GroundHeight& groundToUse)
        : performance(performanceToRead)
        , ground(groundToUse)
        , loop(performanceToRead.getLoopLength())
    {
    }

    Array<Vector<FootHold>, 2> plan(const PerformanceAnalysis& analysis)
    {
        for (int foot = 0; foot < bothFeet.size(); ++foot)
        {
            for (const auto& plant: analysis.planted)
            {
                if (plant.foot == bothFeet[foot])
                    addHoldsOf(plant, foot);
            }

            dropHastyHolds(planned[foot]);
            join(foot);
        }

        takeTurns();
        auto result = Array<Vector<FootHold>, 2> {};

        for (int foot = 0; foot < bothFeet.size(); ++foot)
        {
            for (const auto& step: steps)
            {
                if (step.foot == foot)
                    makeRoomFor(step);
            }

            for (const auto& each: planned[foot])
            {
                auto hold = each.hold;
                hold.offAsItLands = offFromTake(foot, hold.place, hold.time.start);
                hold.offAsItLeaves = offFromTake(foot, hold.place, hold.time.end);
                result[foot].add(hold);
            }
        }

        return result;
    }

private:
    Vec3 offFromTake(int foot, const Vec3& place, float time) const
    {
        auto moment = performance.at(time);
        auto ball = performance.getFit().ballOf(bothFeet[foot]);
        auto off = place - performance.placeAt(time, ball);
        off.y += moment.footing.position.y - place.y
                 + performance.getFit().restingPlaceOf(ball).y
                       * performance.getCharacterScale();
        return off;
    }

    FootHold holdAt(int foot, float time) const
    {
        const auto& fit = performance.getFit();
        auto scale = performance.getCharacterScale();
        auto moment = performance.at(time);
        auto ball = fit.ballOf(bothFeet[foot]);
        auto ankle = endJointOf(bothFeet[foot]);

        auto result = FootHold {
            .place = moment.footing.toWorld(fit.placeOf(moment.body, ball) * scale),
            .heading =
                moment.footing.heading + headingOf(moment.body.turnOf(ankle))};
        result.normal = groundNormalAt(ground, result.place);
        result.place.y = ground(result.place) + fit.restingPlaceOf(ball).y * scale;
        return result;
    }

    float settledTime(const TimeSpan& time) const
    {
        auto middle = 0.5f * (time.start + time.end);
        const auto& phrase =
            performance.getPhrase(performance.leadAt(middle).phrase);
        auto settled = phrase.start + phrase.fade;

        if (loop > 0.f && settled >= loop + time.start - quickStep)
            settled -= loop;

        return std::clamp(settled, time.start, time.end);
    }

    bool goesOnAcrossSeam(const TimeSpan& time) const
    {
        constexpr auto near = 1e-3f;

        if (loop <= 0.f || time.start > near)
            return false;

        auto lead = performance.leadOf(performance.leadAt(0.f).phrase);
        return lead.end > loop + near || lead.start < -near;
    }

    void addHoldsOf(const PlantedFoot& plant, int foot)
    {
        constexpr auto furthestDrift = 0.1f;
        constexpr auto sampleSeconds = 0.05f;

        auto settled = settledTime(plant.time);
        auto current = holdAt(foot, settled);
        current.time = plant.time;
        auto goesOn = goesOnAcrossSeam(plant.time);

        for (auto time = settled; time < plant.time.end - longestJoin;
             time += sampleSeconds)
        {
            auto standing = holdAt(foot, time);

            if (acrossGround(standing.place, current.place) < furthestDrift)
                continue;

            current.time.end = time;
            planned[foot].add({.hold = current, .goesOn = goesOn});
            goesOn = false;
            current = standing;
            current.time = {.start = time, .end = plant.time.end};
        }

        planned[foot].add({.hold = current, .goesOn = goesOn});
    }

    bool areJoined(const Vector<PlannedHold>& all, int from, int to) const
    {
        return gapBetween(all, from, to) <= longestJoin;
    }

    float gapBetween(const Vector<PlannedHold>& all, int from, int to) const
    {
        auto next = all[to].hold.time.start + (to <= from ? loop : 0.f);
        return next - all[from].hold.time.end;
    }

    // A stance too short to step to, which the foot passes over instead.
    void dropHastyHolds(Vector<PlannedHold>& all) const
    {
        constexpr auto shortest = 0.1f;

        for (int i = 0; i + 1 < all.size();)
        {
            const auto& from = all[i].hold;
            const auto& to = all[i + 1].hold;
            auto isStep = areJoined(all, i, i + 1)
                          && acrossGround(from.place, to.place) > unnoticedStep;
            auto shorter = from.time.getLength() < to.time.getLength() ? i : i + 1;

            if (!isStep || all[shorter].hold.time.getLength() >= shortest)
            {
                ++i;
                continue;
            }

            all.erase(all.begin() + shorter);
            i = std::max(i - 1, 0);
        }
    }

    int firstToJoin(const Vector<PlannedHold>& all) const
    {
        auto before = [&](int index)
        { return index > 0 ? index - 1 : all.size() - 1; };

        for (int i = 0; loop > 0.f && i < all.size(); ++i)
        {
            if (!areJoined(all, before(i), i))
                return i;
        }

        for (int i = 0; loop > 0.f && i < all.size(); ++i)
        {
            if (!all[i].goesOn)
                return i;
        }

        return 0;
    }

    void join(int foot)
    {
        auto& all = planned[foot];

        if (all.size() < 2)
            return;

        auto first = firstToJoin(all);
        auto joins = loop > 0.f ? all.size() : all.size() - 1;

        for (int i = 0; i < joins; ++i)
        {
            auto from = (first + i) % all.size();
            auto to = (from + 1) % all.size();

            if (!areJoined(all, from, to))
                continue;

            const auto& left = all[from].hold;
            auto& next = all[to].hold;
            auto distance = acrossGround(left.place, next.place);
            auto closesLoop = i == all.size() - 1;

            if (!closesLoop && (all[to].goesOn || distance <= unnoticedStep))
            {
                next.place = left.place;
                next.heading = left.heading;
                next.normal = left.normal;
                continue;
            }

            if (distance > 0.f)
                addStep(foot, from, to, distance);
        }
    }

    void addStep(int foot, int from, int to, float distance)
    {
        constexpr auto secondsPerMetre = 0.4f;
        constexpr auto longestStep = 0.35f;

        const auto& left = planned[foot][from].hold.time;
        planned[foot][to].hold.isSteppedTo = true;
        steps.add({.foot = foot,
                   .from = from,
                   .to = to,
                   .middle = left.end + 0.5f * gapBetween(planned[foot], from, to),
                   .seconds = std::clamp(
                       distance * secondsPerMetre + 0.1f, quickStep, longestStep)});
    }

    // One foot after the other, first the one that leads the way.
    void takeTurns()
    {
        for (auto& a: steps)
        {
            for (auto& b: steps)
            {
                auto together = 0.5f * (a.seconds + b.seconds);

                if (a.foot != 0 || b.foot != 1
                    || std::abs(a.middle - b.middle) >= together)
                    continue;

                auto way = wayOf(a) + wayOf(b);
                auto ahead = dot(way,
                                 planned[0][a.from].hold.place
                                     - planned[1][b.from].hold.place);
                auto& first = ahead >= 0.f ? a : b;
                auto& second = ahead >= 0.f ? b : a;
                auto middle = 0.5f * (a.middle + b.middle);
                first.middle = middle - 0.5f * first.seconds;
                second.middle = middle + 0.5f * second.seconds;
            }
        }
    }

    Vec3 wayOf(const PlannedStep& step) const
    {
        return planned[step.foot][step.to].hold.place
               - planned[step.foot][step.from].hold.place;
    }

    void makeRoomFor(const PlannedStep& step)
    {
        auto& from = planned[step.foot][step.from].hold.time;
        auto& to = planned[step.foot][step.to].hold.time;
        auto shift = step.to <= step.from ? loop : 0.f;
        auto earliest = 0.5f * (from.start + from.end);
        auto latest = 0.5f * (to.start + to.end) + shift;

        from.end = std::max(step.middle - 0.5f * step.seconds, earliest);
        to.start = std::min(step.middle + 0.5f * step.seconds, latest) - shift;
    }

    const Performance& performance;
    const GroundHeight& ground;
    float loop = 0.f;
    Array<Vector<PlannedHold>, 2> planned;
    Vector<PlannedStep> steps;
};
} // namespace

Array<Vector<FootHold>, 2> planFootHolds(const Performance& performance,
                                         const PerformanceAnalysis& analysis,
                                         const GroundHeight& ground)
{
    auto planner = HoldPlanner {performance, ground};
    return planner.plan(analysis);
}
} // namespace EACPModels
