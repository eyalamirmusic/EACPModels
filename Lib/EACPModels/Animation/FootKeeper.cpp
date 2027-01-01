#include "FootKeeper.h"

#include "BodyRest.h"
#include "BoneTurns.h"
#include "PoseShaper.h"
#include "StandingLeg.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
// A foot that lands this close to its hold is planted where it is.
constexpr auto landsWithin = 0.003f;
// One that stands this close to where the new clip has it stays there.
constexpr auto staysWithin = 0.03f;
constexpr auto letGoSeconds = 0.25f;
// How soon the body gives way for a foot that lands.
constexpr auto firmSeconds = 0.12f;

// From one place at a speed to another at rest.
Vec3 arrivingAt(const Vec3& from,
                const Vec3& velocity,
                const Vec3& to,
                float seconds,
                float share)
{
    auto left = 1.f - share;
    return lerp(from, to, easedThrough(share))
           + velocity * (seconds * share * left * left);
}

float levelDistance(const Vec3& from, const Vec3& to)
{
    return std::hypot(to.x - from.x, to.z - from.z);
}

// The larger one, with the corner where they cross rounded off over the width.
float smoothlyLarger(float a, float b, float width)
{
    if (width <= 0.f)
        return std::max(a, b);

    auto near = std::max(width - std::abs(a - b), 0.f) / width;
    return std::max(a, b) + near * near * width * 0.25f;
}

// Near its full length a leg gains little reach while its knee still turns fast,
// so a knee that comes to its end at once looks struck. This slows it down.
float keptFromStraight(float bend)
{
    constexpr auto straightestBend = 0.19f;
    constexpr auto easesOver = 0.07f;

    auto over = std::exp((straightestBend - bend) / easesOver);
    return bend + easesOver * std::log1p(over);
}

// How far the knee bends for the ankle to be that far from the hip, and back.
struct KneeReach
{
    explicit KneeReach(const StandingLeg& leg)
        : upper(length(leg.limb.joint - leg.limb.root))
        , lower(length(leg.limb.end - leg.limb.joint))
    {
    }

    float bendAt(float away) const
    {
        auto cosine =
            (away * away - upper * upper - lower * lower) / (2.f * upper * lower);
        return std::acos(std::clamp(cosine, -1.f, 1.f));
    }

    float awayAt(float bend) const
    {
        return std::sqrt(upper * upper + lower * lower
                         + 2.f * upper * lower * std::cos(bend));
    }

    float upper = 0.f;
    float lower = 0.f;
};
} // namespace

FootKeeper::FootKeeper(const Model& modelToStand, int firstNode)
    : model(&modelToStand)
    , rig(makeStandingRig(modelToStand, firstNode))
    , canStand(rig.has(BodyJoint::Pelvis) && legNodesOf(rig, 0).isWhole()
               && legNodesOf(rig, 1).isWhole())
{
    auto either = [&](BodyJoint ball, BodyJoint foot)
    { return rig.nodeOf(rig.has(ball) ? ball : foot); };

    balls[0] = either(BodyJoint::LeftBall, BodyJoint::LeftFoot);
    balls[1] = either(BodyJoint::RightBall, BodyJoint::RightFoot);
}

void FootKeeper::reset()
{
    feet = Array<Foot, 2> {};
    hasShown = false;
    changing = 0.f;
    unhurried.reset();
    sunk.settle(0.f);
}

void FootKeeper::changeClip()
{
    changing = 0.6f;
    unhurried.reset();
}

void FootKeeper::keepHeading(int foot)
{
    auto& kept = feet[foot];

    if (kept.phase == Phase::Planted && !kept.keptHeading)
        kept.keptHeading = kept.heading;
}

void FootKeeper::stepUnhurried(float seconds, float lift)
{
    unhurried = StepManner {.seconds = seconds, .lift = lift};
}

bool FootKeeper::isPlanted(int foot) const
{
    return feet[foot].phase == Phase::Planted;
}

void FootKeeper::startStep(Foot& foot, const Vec3& goal) const
{
    constexpr auto shortest = 0.22f;
    constexpr auto longest = 0.42f;
    constexpr auto secondsPerMetre = 0.6f;
    constexpr auto quickLift = 0.045f;

    foot.phase = Phase::Stepping;
    foot.stepLift = quickLift;
    foot.goal = goal;
    foot.stepFrom = foot.shown;
    foot.stepVelocity = foot.velocity;
    foot.seconds = 0.f;
    foot.stepSeconds =
        std::min(shortest + secondsPerMetre * length(goal - foot.shown), longest);
}

Vec3 FootKeeper::wayFor(const Foot& foot, const Vec3& shift) const
{
    auto fading = 1.f - easedThrough(foot.sinceWayGiven / letGoSeconds);
    return shift * easedThrough(foot.firmness) + foot.wayGiven * fading;
}

void FootKeeper::loosen(Foot& foot, const Vec3& shift) const
{
    foot.wayGiven = wayFor(foot, shift);
    foot.sinceWayGiven = 0.f;
    foot.firmness = 0.f;
}

void FootKeeper::letGo(Foot& foot, const Vec3& lastNatural) const
{
    foot.phase = Phase::InAir;
    foot.offset = foot.shown - lastNatural;
    foot.offsetVelocity = foot.velocity - foot.naturalVelocity;
    loosen(foot, foot.offset);
    foot.seconds = 0.f;
    foot.isLifted = changing > 0.f;
}

// A knee in the air takes up a new speed little by little: what the pose changes
// faster than that, it catches up with.
void FootKeeper::easeKnee(Foot& foot,
                          StandingLeg& leg,
                          const Vec3& hip,
                          float deltaSeconds) const
{
    // In radians a second squared.
    constexpr auto gentlest = 90.f;
    constexpr auto catchUpSeconds = 0.14f;
    constexpr auto leastBend = 0.1f;
    // Over less than this, rounding errors pass for speed.
    constexpr auto shortestMeasured = 0.002f;
    // The ball of a foot is soft.
    constexpr auto mostSunk = 0.0035f;

    auto reach = KneeReach {leg};
    auto toAnkle = leg.place - hip;
    auto away = length(toAnkle);
    auto isInAir = foot.phase == Phase::InAir;
    auto loose = easedThrough(foot.looseness);
    auto bend = reach.bendAt(away);
    bend = std::lerp(bend, keptFromStraight(bend), loose);

    foot.sinceBend += deltaSeconds;

    if (foot.sinceBend >= shortestMeasured)
    {
        auto speed = (bend - foot.bend) / foot.sinceBend;
        auto gained = speed - foot.bendSpeed;
        auto most = gentlest * 0.5f * (foot.sinceBend + foot.bendSeconds);

        if (foot.phase != Phase::Planted && foot.bends > 1)
            foot.bendLag.velocity -= gained - std::clamp(gained, -most, most);

        foot.bend = bend;
        foot.bendSpeed = speed;
        foot.bendSeconds = foot.sinceBend;
        foot.sinceBend = 0.f;
        ++foot.bends;
    }

    foot.bendLag.step(0.f, catchUpSeconds, deltaSeconds);

    auto lag = foot.bendLag.value * (isInAir ? 1.f : loose);
    auto eased = std::max(bend + lag, std::min(bend, leastBend));
    auto lowest = leg.place.y - std::max(foot.shown.y - foot.goal.y, 0.f) - mostSunk;
    leg.place = hip + toAnkle * (reach.awayAt(eased) / away);

    if (isInAir)
        leg.place.y = std::max(leg.place.y, lowest);
}

// Only ever one foot at a time, the one that is further off first.
void FootKeeper::chooseStep(const Holds& holds)
{
    auto furthest = staysWithin;
    auto chosen = -1;

    for (int i = 0; i < 2; ++i)
    {
        if (feet[i].phase != Phase::Planted || feet[1 - i].phase != Phase::Planted
            || !holds[i] || !holds[1 - i])
            continue;

        if (auto away = levelDistance(feet[i].goal, *holds[i]); away > furthest)
        {
            furthest = away;
            chosen = i;
        }
    }

    if (chosen < 0)
        return;

    auto& foot = feet[chosen];
    loosen(foot, foot.shown - foot.natural);
    startStep(foot, *holds[chosen]);

    if (unhurried)
    {
        foot.stepSeconds = unhurried->seconds;
        foot.stepLift = unhurried->lift;
        unhurried.reset();
    }
}

Vec3 FootKeeper::placeFor(Foot& foot,
                          const Vec3& lastNatural,
                          const std::optional<Vec3>& hold,
                          float deltaSeconds) const
{
    constexpr auto lifted = 0.02f;
    constexpr auto fullLiftFrom = 0.12f;
    constexpr auto clearance = 0.025f;
    constexpr auto clearSeconds = 0.35f;
    // A foot further off its way takes longer to get there, so that it is clear of
    // the ground before it goes fast.
    constexpr auto secondsPerMetre = 1.f;
    constexpr auto longestWait = 0.1f;

    if (foot.phase != Phase::InAir && !hold)
        letGo(foot, lastNatural);

    foot.seconds += deltaSeconds;

    if (foot.phase == Phase::InAir)
    {
        auto takes = letGoSeconds
                     + std::min(levelDistance(foot.offset, {}) * secondsPerMetre,
                                longestWait);
        auto share = std::min(foot.seconds / takes, 1.f);
        auto place =
            foot.natural
            + arrivingAt(foot.offset, foot.offsetVelocity, {}, takes, share);

        if (share < 1.f)
            place.y = std::max(place.y, std::min(foot.natural.y, foot.goal.y));

        if (foot.isLifted && foot.seconds < clearSeconds)
        {
            auto swing = std::sin(eacp::Maths::pi * foot.seconds / clearSeconds);
            auto up = swing * swing;
            place.y =
                smoothlyLarger(place.y, foot.goal.y + clearance * up, lifted * up);
        }

        if (!hold)
            return place;

        if (length(place - *hold) > landsWithin)
        {
            startStep(foot, *hold);
            foot.seconds = deltaSeconds;
        }
        else
        {
            foot.phase = Phase::Planted;
            foot.goal = {place.x, hold->y, place.z};
        }
    }

    if (foot.phase == Phase::Planted)
        return foot.goal;

    auto share = std::min(foot.seconds / foot.stepSeconds, 1.f);
    auto place = arrivingAt(
        foot.stepFrom, foot.stepVelocity, foot.goal, foot.stepSeconds, share);
    auto swing = std::sin(eacp::Maths::pi * share);
    auto lift =
        foot.stepLift
        * std::min(levelDistance(foot.stepFrom, foot.goal) / fullLiftFrom, 1.f);
    place.y = std::max(place.y, std::min(foot.stepFrom.y, foot.goal.y))
              + lift * swing * swing;

    if (share >= 1.f)
        foot.phase = Phase::Planted;

    return place;
}

void FootKeeper::applyTo(Pose& pose,
                         const Footing& footing,
                         const Holds& holds,
                         float deltaSeconds)
{
    if (!canStand || pose.locals.size() < model->nodes.size())
        return;

    auto shaper = PoseShaper {*model, pose};
    auto naturals = Array<Vec3, 2> {footing.toWorld(shaper.positionOf(balls[0])),
                                    footing.toWorld(shaper.positionOf(balls[1]))};

    if (!hasShown)
    {
        for (int i = 0; i < 2; ++i)
        {
            feet[i] = {.phase = holds[i] ? Phase::Planted : Phase::InAir,
                       .shown = naturals[i],
                       .natural = naturals[i],
                       .goal = naturals[i],
                       .firmness = holds[i] ? 1.f : 0.f,
                       .looseness = holds[i] ? 0.f : 1.f,
                       .heading = footHeading(shaper, footing, i)};
        }

        hasShown = true;
        return;
    }

    chooseStep(holds);
    changing = std::max(changing - deltaSeconds, 0.f);

    auto shifts = Array<Vec3, 2> {};

    for (int i = 0; i < 2; ++i)
    {
        auto& foot = feet[i];
        auto lastNatural = foot.natural;
        auto lastShown = foot.shown;
        foot.natural = naturals[i];

        if (deltaSeconds > 0.f)
            foot.naturalVelocity =
                (foot.natural - lastNatural) * (1.f / deltaSeconds);

        foot.shown = placeFor(foot, lastNatural, holds[i], deltaSeconds);

        if (deltaSeconds > 0.f)
            foot.velocity = (foot.shown - lastShown) * (1.f / deltaSeconds);

        auto firms = foot.phase != Phase::InAir;
        auto takes = foot.phase == Phase::Stepping ? foot.stepSeconds
                     : firms                       ? firmSeconds
                                                   : letGoSeconds;
        auto step = deltaSeconds / takes;
        foot.looseness =
            std::clamp(foot.looseness + (firms ? -step : step), 0.f, 1.f);
        foot.firmness = firms ? std::min(foot.firmness + step, 1.f) : 0.f;
        foot.sinceWayGiven += deltaSeconds;
        shifts[i] = footing.toLocal(foot.shown) - footing.toLocal(naturals[i]);
    }

    place(shaper, footing, shifts, deltaSeconds);
}

float FootKeeper::footHeading(const PoseShaper& shaper,
                              const Footing& footing,
                              int side) const
{
    auto joint = side == 0 ? BodyJoint::LeftFoot : BodyJoint::RightFoot;
    auto turned =
        shaper.rotationOf(rig.nodeOf(joint)) * rig.rotationOf(joint).inverse();
    return footing.heading + headingOf(turned);
}

void FootKeeper::twistFoot(const PoseShaper& shaper,
                           const Footing& footing,
                           StandingLeg& leg,
                           int side,
                           float deltaSeconds)
{
    constexpr auto untwistSeconds = 0.2f;

    auto& foot = feet[side];
    auto posed = footHeading(shaper, footing, side);

    if (foot.phase != Phase::Planted)
        foot.keptHeading.reset();

    if (foot.keptHeading)
        foot.twist.settle(nearestAngle(*foot.keptHeading - posed));
    else
        foot.twist.step(0.f, untwistSeconds, deltaSeconds);

    foot.heading = posed + foot.twist.value;

    auto turn = turnedToHeading(foot.twist.value);
    auto ball = shaper.positionOf(balls[side]);
    leg.footRotation = turn * leg.footRotation;
    leg.place = ball + turn * (leg.place - ball);
}

// The body goes down as soon as a foot needs it, and comes up again gently, however
// suddenly that foot lets go of the ground.
void FootKeeper::sinkWithinReach(PoseShaper& shaper,
                                 const Array<StandingLeg, 2>& legs,
                                 float deltaSeconds)
{
    constexpr auto riseSeconds = 0.16f;
    constexpr auto fastestSink = 0.2f;

    auto pelvis = rig.nodeOf(BodyJoint::Pelvis);
    auto before = shaper.positionOf(pelvis).y;
    keepWithinReach(shaper, pelvis, legs);
    auto place = shaper.positionOf(pelvis);
    auto needed = std::max(before - place.y, 0.f);
    auto last = sunk.value;
    sunk.step(needed, riseSeconds, deltaSeconds);

    if (sunk.value < needed)
    {
        sunk.value = needed;
        sunk.velocity =
            deltaSeconds > 0.f ? std::max(needed - last, 0.f) / deltaSeconds : 0.f;
        sunk.velocity = std::min(sunk.velocity, fastestSink);
    }

    place.y -= sunk.value - needed;
    shaper.setPosition(pelvis, place);
}

// The body gives way for a foot that stands, and a foot in the air for the body.
void FootKeeper::place(PoseShaper& shaper,
                       const Footing& footing,
                       const Array<Vec3, 2>& shifts,
                       float deltaSeconds)
{
    constexpr auto least = 1e-4f;

    auto isAsPosed = [&](int i)
    {
        return feet[i].phase == Phase::Planted && length(shifts[i]) <= least
               && std::abs(feet[i].twist.value) <= least;
    };
    auto toModel = turnedToHeading(-footing.heading);
    auto legs = Array<StandingLeg, 2> {standingLegOf(shaper, rig, 0),
                                       standingLegOf(shaper, rig, 1)};

    if (!legs[0].isSolvable() || !legs[1].isSolvable())
        return;

    auto goals = Array<Vec3, 2> {};

    for (int i = 0; i < 2; ++i)
    {
        auto& leg = legs[i];

        twistFoot(shaper, footing, leg, i, deltaSeconds);
        goals[i] = leg.place + shifts[i];
        leg.place += toModel * wayFor(feet[i], feet[i].shown - feet[i].natural);
        leg.yieldSoftly();
    }

    auto staysAsPosed =
        isAsPosed(0) && isAsPosed(1) && std::abs(sunk.value) <= least;

    if (!staysAsPosed)
        sinkWithinReach(shaper, legs, deltaSeconds);

    for (int i = 0; i < 2; ++i)
    {
        auto& leg = legs[i];
        auto loose = easedThrough(feet[i].looseness);
        auto hip = shaper.positionOf(leg.nodes.thigh);

        leg.place = goals[i];
        leg.place += leg.pullOn(hip) * -loose;
        easeKnee(feet[i], leg, hip, deltaSeconds);

        if (!staysAsPosed || loose > 0.f)
            leg.standOn(shaper);
    }
}
} // namespace EACPModels
