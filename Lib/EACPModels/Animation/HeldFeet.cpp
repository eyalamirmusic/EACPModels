#include "HeldFeet.h"

#include "BoneTurns.h"
#include "FootHolds.h"
#include "FootPlacing.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels
{
namespace
{
constexpr auto upward = Vec3 {0.f, 1.f, 0.f};

struct Grip
{
    const FootHold* hold = nullptr;
    float weight = 0.f;
};

// What holds a foot at a moment: what it leaves and what it lands on.
struct FootGrip
{
    float getWeight() const { return std::min(last.weight + next.weight, 1.f); }

    // How far the holds have the ball from where the take has it.
    Vec3 pulledFrom(const Vec3& natural) const
    {
        auto result = Vec3 {};

        if (last.hold != nullptr)
            result +=
                (followsTake ? last.hold->offAsItLeaves : last.hold->place - natural)
                * last.weight;

        if (next.hold != nullptr)
            result +=
                (followsTake ? next.hold->offAsItLands : next.hold->place - natural)
                * next.weight;

        return result;
    }

    Grip last {};
    Grip next {};
    // Off the ground on the way of the take, moved by what it is off by at either
    // end, rather than held or on a step of its own.
    bool followsTake = false;
    // Between the two: from 0 to 1.
    float passed = 0.f;
    float lift = 0.f;
    // What is under the ball at the least, so that a foot dragged along is lifted.
    float clearance = 0.f;
};

float clearanceBetween(const FootHold& from, const FootHold& to, float seconds)
{
    constexpr auto most = 0.025f;
    constexpr auto liftedFrom = 0.1f;
    constexpr auto longestDrag = 0.8f;

    auto distance = std::hypot(to.place.x - from.place.x, to.place.z - from.place.z);
    return most * easedThrough(distance / liftedFrom)
           * easedThrough(2.f - 2.f * seconds / longestDrag);
}

struct HoldInTime
{
    const FootHold* hold = nullptr;
    TimeSpan time {};
};

FootGrip gripBetween(const HoldInTime& last, const HoldInTime& next, float time)
{
    constexpr auto easeSeconds = 0.2f;
    constexpr auto stepLift = 0.04f;

    auto result =
        FootGrip {.last = {.hold = last.hold}, .next = {.hold = next.hold}};

    if (last.hold != nullptr && time <= last.time.end)
    {
        result.last.weight = 1.f;
        return result;
    }

    result.followsTake = true;
    auto gap = last.hold != nullptr && next.hold != nullptr
                   ? next.time.start - last.time.end
                   : 2.f * easeSeconds;
    auto ease = std::min(easeSeconds, gap);

    if (last.hold != nullptr)
    {
        result.passed = std::clamp((time - last.time.end) / gap, 0.f, 1.f);
        result.last.weight = 1.f - easedThrough((time - last.time.end) / ease);
    }

    if (next.hold != nullptr)
        result.next.weight = easedThrough(1.f - (next.time.start - time) / ease);

    if (last.hold == nullptr || next.hold == nullptr)
        return result;

    auto swing = std::sin(eacp::Maths::pi * result.passed);

    if (next.hold->isSteppedTo)
    {
        result.followsTake = false;
        result.next.weight = easedThrough(result.passed);
        result.last.weight = 1.f - result.next.weight;
        result.lift = stepLift * swing * swing;
    }
    else
    {
        result.clearance =
            clearanceBetween(*last.hold, *next.hold, gap) * swing * swing;
    }

    return result;
}

FootGrip gripAt(const Vector<FootHold>& holds, float loop, float time)
{
    auto last = HoldInTime {};
    auto next = HoldInTime {};

    auto consider = [&](const FootHold& hold, float shift)
    {
        auto placed = HoldInTime {.hold = &hold,
                                  .time = {.start = hold.time.start + shift,
                                           .end = hold.time.end + shift}};
        auto isPast = placed.time.start <= time;

        if (isPast && (last.hold == nullptr || placed.time.start > last.time.start))
            last = placed;

        if (!isPast && (next.hold == nullptr || placed.time.start < next.time.start))
            next = placed;
    };

    for (const auto& hold: holds)
    {
        consider(hold, 0.f);

        if (loop > 0.f)
        {
            consider(hold, -loop);
            consider(hold, loop);
        }
    }

    return gripBetween(last, next, time);
}

// The foot is up before it gets to higher ground, and stays up until it is over
// lower ground.
float heightBetween(float from, float to, float passed)
{
    auto share = to > from ? 2.f * passed : 2.f * passed - 1.f;
    return std::lerp(from, to, easedThrough(share));
}

// As little as keeps the foot's own turn near that of its hold.
float turnTowardHold(float held, float heading)
{
    constexpr auto pivotsBeyond = 0.35f;
    constexpr auto givesUpFrom = 2.f;

    auto away = nearestAngle(held - heading);
    auto left = (eacp::Maths::pi - std::abs(away)) / (eacp::Maths::pi - givesUpFrom);
    return std::clamp(away, -pivotsBeyond, pivotsBeyond) * easedThrough(left);
}

class FootSetter
{
public:
    FootSetter(const Performance& performance,
               const GroundHeight& groundToUse,
               BodyMoment& momentToSet)
        : fit(performance.getFit())
        , scale(performance.getCharacterScale())
        , ground(groundToUse)
        , moment(momentToSet)
    {
    }

    float supportOf(BodyLimb foot, const FootGrip& grip) const
    {
        auto resting = fit.restingPlaceOf(fit.ballOf(foot)).y * scale;
        auto under = [&](const Grip& each) { return each.hold->place.y - resting; };

        if (grip.last.hold == nullptr && grip.next.hold == nullptr)
            return ground(moment.footing.position);

        if (grip.last.hold == nullptr)
            return under(grip.next);

        if (grip.next.hold == nullptr)
            return under(grip.last);

        return heightBetween(under(grip.last), under(grip.next), grip.passed);
    }

    void raiseBody(float by)
    {
        moment.body = fit.shifted(moment.body, upward * (by / scale));
    }

    // From where the take has it, raised, to where its holds have it. Turns the
    // foot in the body, and gives where its ball goes.
    FootGoal set(BodyLimb foot, const FootGrip& grip, float raised)
    {
        auto ball = fit.ballOf(foot);
        auto natural = inWorld(fit.placeOf(moment.body, ball)) + upward * raised;
        auto place = natural + grip.pulledFrom(natural) + upward * grip.lift;

        turnOntoHold(foot, grip);
        raiseHeel(foot, place, grip.getWeight());
        place.y += depthUnderGround(foot, place, grip);

        return {.foot = foot,
                .point = ball,
                .place = moment.footing.toLocal(place) * (1.f / scale),
                .firmness = grip.getWeight()};
    }

private:
    Vec3 inWorld(const Vec3& place) const
    {
        return moment.footing.toWorld(place * scale);
    }

    void turnOntoHold(BodyLimb foot, const FootGrip& grip)
    {
        auto& ankle = moment.body.turnOf(endJointOf(foot));
        auto& toes = moment.body.turnOf(fit.ballOf(foot).joint);
        auto heading = headingOf(ankle);
        auto by = 0.f;
        auto tilt = Vec3 {};

        for (const auto& each: {grip.last, grip.next})
        {
            if (each.hold == nullptr)
                continue;

            by += each.weight
                  * turnTowardHold(each.hold->heading,
                                   moment.footing.heading + heading);
            tilt += cross(upward, each.hold->normal) * each.weight;
        }

        auto tiltHere = turnedToHeading(-moment.footing.heading) * tilt;
        auto tilted =
            Quat::fromAxisAngle(tiltHere, std::asin(std::min(length(tilt), 1.f)));
        auto turned = tilted * turnedToHeading(by);
        auto flat = tilted * turnedToHeading(heading + by);
        ankle = normalize(turned * ankle);
        toes = normalize(slerp(turned * toes, flat, grip.getWeight()));
    }

    // From the ball of the foot, in the world.
    Vec3 fromBall(const BodyPoint& ball, const BodyPoint& point) const
    {
        return inWorld(fit.placeOf(moment.body, point))
               - inWorld(fit.placeOf(moment.body, ball));
    }

    void raiseHeel(BodyLimb foot, const Vec3& ballPlace, float weight)
    {
        auto toHeel = fromBall(fit.ballOf(foot), fit.heelOf(foot));
        auto heel = ballPlace + toHeel;
        auto under = ground(heel) - heel.y;
        auto reach = length(toHeel);

        if (under <= 0.f || reach <= 0.f || weight <= 0.f)
            return;

        auto pitchAt = [&](float height)
        { return std::asin(std::clamp(height / reach, -1.f, 1.f)); };
        auto axis = turnedToHeading(-moment.footing.heading) * cross(toHeel, upward);
        auto by = weight * (pitchAt(toHeel.y + under) - pitchAt(toHeel.y));
        auto& ankle = moment.body.turnOf(endJointOf(foot));
        ankle = normalize(Quat::fromAxisAngle(axis, by) * ankle);
    }

    // Rises before a kerb for a foot that is on its way up to it.
    float groundOnTheWay(const Vec3& place, const FootGrip& grip) const
    {
        constexpr auto samples = 12;
        constexpr auto sampleDistance = 0.025f;
        constexpr auto climb = 0.5f;
        constexpr auto levelRise = 0.03f;
        constexpr auto risesWithin = 0.15f;

        auto here = ground(place);

        if (!grip.followsTake || grip.last.hold == nullptr
            || grip.next.hold == nullptr
            || grip.next.hold->place.y < grip.last.hold->place.y + levelRise)
            return here;

        auto way = grip.next.hold->place - place;
        way.y = 0.f;
        auto distance = length(way);
        auto highest = here;

        for (int i = 1; i <= samples; ++i)
        {
            auto ahead = sampleDistance * static_cast<float>(i);

            if (ahead < distance)
                highest = std::max(highest,
                                   ground(place + way * (ahead / distance))
                                       - ahead * climb);
        }

        return std::lerp(here, highest, easedThrough(grip.passed / risesWithin));
    }

    float depthUnderGround(BodyLimb foot,
                           const Vec3& ballPlace,
                           const FootGrip& grip) const
    {
        constexpr auto toesLength = 0.06f;

        auto ball = fit.ballOf(foot);
        auto resting = fit.restingPlaceOf(ball).y;
        auto tip =
            BodyPoint {.joint = ball.joint, .offset = {0.f, -resting, toesLength}};
        auto heel = ballPlace + fromBall(ball, fit.heelOf(foot));
        auto toes = ballPlace + fromBall(ball, tip);

        auto lowest =
            groundOnTheWay(ballPlace, grip) + resting * scale + grip.clearance;
        auto depth = lowest - ballPlace.y;
        depth = std::max(depth, ground(heel) - heel.y);
        depth = std::max(depth, (ground(toes) - toes.y) * (1.f - grip.getWeight()));
        return std::max(depth, 0.f);
    }

    const BodyFit& fit;
    float scale = 1.f;
    const GroundHeight& ground;
    BodyMoment& moment;
};
} // namespace

float levelGround(const Vec3&)
{
    return 0.f;
}

HeldFeet::HeldFeet(const Performance& performanceToHold,
                   const PerformanceAnalysis& analysis,
                   GroundHeight groundToStandOn)
    : performance(&performanceToHold)
    , ground(std::move(groundToStandOn))
    , holds(planFootHolds(performanceToHold, analysis, ground))
{
}

const Vector<FootHold>& HeldFeet::holdsOf(BodyLimb foot) const
{
    return holds[foot == BodyLimb::RightFoot ? 1 : 0];
}

HeldMoment HeldFeet::at(float time) const
{
    constexpr auto furthestShift = 0.5f;

    auto result = HeldMoment {.moment = performance->at(time)};
    auto setter = FootSetter {*performance, ground, result.moment};
    auto loop = performance->getLoopLength();
    auto within = loop > 0.f ? time - loop * std::floor(time / loop) : time;
    auto grips = Array<FootGrip, 2> {};
    auto raised = Array<float, 2> {};
    auto goals = Array<FootGoal, 2> {};

    for (int i = 0; i < bothFeet.size(); ++i)
    {
        grips[i] = gripAt(holds[i], loop, within);
        raised[i] = setter.supportOf(bothFeet[i], grips[i])
                    - result.moment.footing.position.y;
    }

    for (int i = 0; i < bothFeet.size(); ++i)
        goals[i] = setter.set(bothFeet[i], grips[i], raised[i]);

    setter.raiseBody(0.5f * (raised[0] + raised[1]));

    auto placed =
        placeFeet(performance->getFit(), result.moment.body, goals, furthestShift);
    result.moment.body = placed.body;
    result.shortBy = placed.shortBy;
    result.pelvisShift = Footing {.heading = result.moment.footing.heading}.toWorld(
                             placed.pelvisShift)
                         * performance->getCharacterScale();
    return result;
}
} // namespace EACPModels
