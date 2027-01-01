#include "LivingGaze.h"

#include "BodyRest.h"
#include "BoneTurns.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace EACPModels
{
namespace
{
constexpr auto gazeAhead = Vec3 {0.f, 0.f, 1.f};
constexpr auto neverBlinks = std::numeric_limits<double>::infinity();

LookAngles anglesOf(const Vec3& way)
{
    return {std::atan2(way.x, way.z), std::atan2(way.y, std::hypot(way.x, way.z))};
}

Quat turnToLook(const LookAngles& look)
{
    return turnedToHeading(look.left)
           * Quat::fromAxisAngle({1.f, 0.f, 0.f}, -look.up);
}

// The angles of what can be followed: those of a target that goes round behind
// return to straight ahead, so that they never flip from one side to the other.
LookAngles followedAngles(const Vec3& way)
{
    constexpr auto letsGoFrom = 2.2f;
    constexpr auto levelEnough = 0.3f;

    auto look = anglesOf(way);
    auto left = easedThrough((eacp::Maths::pi - std::abs(look.left))
                             / (eacp::Maths::pi - letsGoFrom));
    auto level = std::hypot(way.x, way.z);

    return {look.left * left * easedThrough(level / levelEnough), look.up * left};
}

LookAngles withinEyeLimits(const LookAngles& look, const GazeLimits& limits)
{
    return {std::clamp(look.left, -limits.sideways, limits.sideways),
            std::clamp(look.up, -limits.down, limits.up)};
}

float shareBetween(float value, float from, float to)
{
    constexpr auto narrowest = 1e-4f;
    return easedThrough((value - from) / std::max(to - from, narrowest));
}

// What is added to a head that stands at `own`, which may be past the limits
// already but is not turned further.
float withinHeadLimit(float added, float own, float least, float most)
{
    return std::clamp(added, std::min(-least - own, 0.f), std::max(most - own, 0.f));
}

int eyeNodeNamed(const Model& model, int firstNode, const std::string& name)
{
    for (int i = std::max(firstNode, 0); i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name == name)
            return i;
    }

    return -1;
}

float shareFromUnit(float value)
{
    return 0.5f * (value + 1.f);
}
} // namespace

LookAngles LookAngles::operator+(const LookAngles& other) const
{
    return {left + other.left, up + other.up};
}

LookAngles LookAngles::operator-(const LookAngles& other) const
{
    return {left - other.left, up - other.up};
}

LookAngles LookAngles::operator*(float factor) const
{
    return {left * factor, up * factor};
}

float LookAngles::size() const
{
    return std::hypot(left, up);
}

void LivingGaze::AngleSpring::step(const LookAngles& target,
                                   float smoothTime,
                                   float seconds)
{
    left.step(target.left, smoothTime, seconds);
    up.step(target.up, smoothTime, seconds);
}

LookAngles LivingGaze::AngleSpring::get() const
{
    return {left.value, up.value};
}

LivingGaze::LivingGaze(const Model& modelToMove,
                       const LivingGazeSettings& settingsToUse,
                       std::uint64_t seed,
                       int firstNode)
    : model(&modelToMove)
    , settings(settingsToUse)
    , rig(makeStandingRig(modelToMove, firstNode))
    , glances(seed, 11)
    , glanceHeights(seed, 12)
    , fixations(seed, 13)
    , fixationHeights(seed, 14)
    , blinkTimes(seed, 15)
    , doubleBlinks(seed, 16)
    , shiftBlinks(seed, 17)
{
    constexpr auto halfBetweenEyes = 0.032f;

    auto rest = restPose(*model);
    auto shaper = PoseShaper {*model, rest};
    auto bodyRest = findBodyRest(makeBodyRig(*model, firstNode));
    auto names = Array<std::string, 2> {settings.leftEye, settings.rightEye};

    for (int side = 0; side < 2; ++side)
    {
        auto& eye = eyes[side];
        eye.node = eyeNodeNamed(*model, firstNode, names[side]);
        eye.offset = eyesPoint().offset;
        eye.offset.x = side == 0 ? halfBetweenEyes : -halfBetweenEyes;

        if (eye.node >= 0)
            eye.rest = bodyRest.turnInBody(shaper.rotationOf(eye.node));
    }

    nextBlink = neverBlinks;

    if (settings.blinksPerMinute > 0.f)
    {
        blink(0.0);
        hasBlinked = false;
    }
}

void LivingGaze::lookAt(const Vec3& targetInWorld)
{
    wantedTarget = targetInWorld;
}

void LivingGaze::lookAround()
{
    wantedTarget.reset();
}

void LivingGaze::setAmount(float amountToUse)
{
    amount = std::clamp(amountToUse, 0.f, 1.f);
}

bool LivingGaze::canPose(const Pose& pose) const
{
    return pose.locals.size() >= model->nodes.size();
}

Quat LivingGaze::turnOf(const PoseShaper& shaper, BodyJoint joint) const
{
    return shaper.rotationOf(rig.nodeOf(joint)) * rig.rotationOf(joint).inverse();
}

LivingGaze::Facing LivingGaze::facingOf(const PoseShaper& shaper) const
{
    using enum BodyJoint;

    auto facing = Facing {};

    for (auto joint: {UpperSpine, MiddleSpine, LowerSpine, Pelvis})
    {
        if (rig.has(joint))
        {
            facing.chest = turnOf(shaper, joint);
            break;
        }
    }

    if (rig.has(Head))
        facing.head =
            anglesOf(facing.chest.inverse() * (turnOf(shaper, Head) * gazeAhead));

    return facing;
}

LivingGaze::Head LivingGaze::headOf(const PoseShaper& shaper,
                                    const Facing& facing) const
{
    auto node = rig.nodeOf(BodyJoint::Head);
    auto head = Head {};
    head.turn = node >= 0 ? turnOf(shaper, BodyJoint::Head) : facing.chest;

    auto place = node >= 0 ? shaper.positionOf(node) : Vec3 {};

    for (int side = 0; side < 2; ++side)
    {
        const auto& eye = eyes[side];
        head.eyes[side] = eye.node >= 0 ? shaper.positionOf(eye.node)
                                        : place + head.turn * eye.offset;
    }

    return head;
}

LivingGaze::Head LivingGaze::turnBody(PoseShaper& shaper, const Facing& facing) const
{
    struct Turned
    {
        int node = -1;
        Quat rotation;
    };

    auto turned = Vector<Turned> {};

    auto add = [&](BodyJoint joint, const LookAngles& from, const LookAngles& by)
    {
        auto node = rig.nodeOf(joint);

        if (node < 0)
            return;

        auto turn = facing.chest * turnToLook(from + by * amount)
                    * turnToLook(from).inverse() * facing.chest.inverse();
        turned.add(Turned {node, turn * shaper.rotationOf(node)});
    };

    add(BodyJoint::UpperSpine, {}, chestTurn.get());
    add(BodyJoint::Neck, {}, neckTurn.get());
    add(BodyJoint::Head, facing.head, headTurn.get());

    for (const auto& [node, rotation]: turned)
        shaper.setRotation(node, rotation);

    return headOf(shaper, facing);
}

LookAngles LivingGaze::glanceAt(double seconds) const
{
    constexpr auto shortestInterval = 0.2f;

    auto interval = std::max(settings.glanceInterval, shortestInterval);
    auto moving = settings.saccadeSeconds
                  + settings.saccadeSecondsPerRadian * settings.glanceSideways;
    auto move = glances.moveAt(seconds / interval, moving / interval);

    return {settings.glanceSideways * glances.during(move),
            settings.glanceUpDown * glanceHeights.during(move)};
}

LookAngles LivingGaze::fixationShift() const
{
    constexpr auto shortestInterval = 0.1f;

    auto interval = std::max(settings.fixationInterval, shortestInterval);
    auto move =
        fixations.moveAt(time / interval, settings.saccadeSeconds / interval);

    return LookAngles {fixations.during(move), fixationHeights.during(move)}
           * settings.fixationSize;
}

LivingGaze::EyeAngles LivingGaze::anglesToward(const Focus& point,
                                               const Head& head,
                                               const Facing& facing) const
{
    constexpr auto shortest = 1e-5f;

    auto between = (head.eyes[0] + head.eyes[1]) * 0.5f;
    auto ahead =
        facing.chest * (turnToLook(facing.head + glanceAt(time)) * gazeAhead);
    auto toPoint = point ? *point - between : ahead * settings.glanceDistance;
    auto away = length(toPoint);
    auto nearest = std::max(settings.nearestFocus, shortest);

    if (away < shortest)
        toPoint = head.turn * gazeAhead * nearest;
    else if (away < nearest)
        toPoint = toPoint * (nearest / away);

    auto angles = EyeAngles {};

    for (int side = 0; side < 2; ++side)
    {
        auto way = between + toPoint - head.eyes[side];

        if (length(way) > shortest)
            angles[side] =
                withinEyeLimits(followedAngles(head.turn.inverse() * normalize(way)),
                                settings.eyeLimits);
    }

    return angles;
}

LivingGaze::EyeAngles LivingGaze::eyeAngles(const Head& head,
                                            const Facing& facing) const
{
    auto angles = anglesToward(focus, head, facing);

    for (int side = 0; side < 2; ++side)
    {
        auto look = angles[side] + fixationShift();

        for (const auto& saccade: saccades)
        {
            auto done = easedThrough(
                static_cast<float>((time - saccade.start) / saccade.seconds));
            look = look + saccade.offsets[side] * (1.f - done);
        }

        angles[side] = withinEyeLimits(look, settings.eyeLimits);
    }

    return angles;
}

LookAngles
    LivingGaze::headGoal(const Head& head, const Facing& facing, double at) const
{
    constexpr auto shortest = 1e-5f;
    constexpr auto easing = 0.05f;
    constexpr auto safelyWithin = 0.9f;

    if (!rig.has(BodyJoint::Head))
        return {};

    auto goal = glanceAt(at) * settings.glanceHeadShare;

    if (focus)
    {
        auto way = *focus - (head.eyes[0] + head.eyes[1]) * 0.5f;

        if (length(way) < shortest)
            return {};

        auto toTarget =
            followedAngles(facing.chest.inverse() * normalize(way)) - facing.head;
        auto angle = toTarget.size();
        auto beyond = std::max(angle - settings.eyesAlone, 0.f);
        auto taken = settings.headShare * beyond * beyond / (beyond + easing);
        taken = std::max(taken, angle - settings.comfortableEyes);
        goal = angle > shortest ? toTarget * (taken / angle) : LookAngles {};

        const auto& limits = settings.eyeLimits;
        auto sideways = limits.sideways * safelyWithin;
        goal = {std::clamp(
                    goal.left, toTarget.left - sideways, toTarget.left + sideways),
                std::clamp(goal.up,
                           toTarget.up - limits.up * safelyWithin,
                           toTarget.up + limits.down * safelyWithin)};
    }

    const auto& limits = settings.headLimits;
    return {withinHeadLimit(
                goal.left, facing.head.left, limits.sideways, limits.sideways),
            withinHeadLimit(goal.up, facing.head.up, limits.down, limits.up)};
}

void LivingGaze::noticeShift(float deltaSeconds,
                             const Pose& pose,
                             const Mat4& toModel)
{
    auto inModel = [&](const Focus& point)
    { return point ? Focus {transformPoint(toModel, *point)} : Focus {}; };

    auto before = inModel(target);
    focus = inModel(wantedTarget);

    if (target == wantedTarget)
        return;

    target = wantedTarget;

    auto turned = pose;
    auto shaper = PoseShaper {*model, turned};
    auto facing = facingOf(shaper);
    auto incoming = headOf(shaper, facing);

    auto wayTo = [&](const Focus& point)
    {
        auto between = (incoming.eyes[0] + incoming.eyes[1]) * 0.5f;

        if (!point || *point == between)
            return facing.head + glanceAt(time);

        return followedAngles(facing.chest.inverse() * normalize(*point - between));
    };

    auto angle = (wayTo(focus) - wayTo(before)).size();

    if (angle <= settings.pursuitSpeed * deltaSeconds)
        return;

    auto head = turnBody(shaper, facing);
    auto from = anglesToward(before, head, facing);
    auto to = anglesToward(focus, head, facing);

    startSaccade({from[0] - to[0], from[1] - to[1]});
    blinkWithShift(angle);

    if (lastShift < 0.0 || time - lastShift > settings.headDelay)
        headSetsOff = time + std::max(settings.headDelay, 0.f);

    lastShift = time;
}

void LivingGaze::startSaccade(const EyeAngles& offsets)
{
    constexpr auto shortest = 1e-3f;

    auto angle = std::max(offsets[0].size(), offsets[1].size());
    auto seconds =
        std::min(settings.saccadeSeconds + settings.saccadeSecondsPerRadian * angle,
                 settings.longestSaccade);
    saccades.add(Saccade {offsets, time, std::max(seconds, shortest)});
}

void LivingGaze::turnHeadToward(const LookAngles& goal, float seconds)
{
    auto joining =
        shareBetween(goal.size(), settings.bodyJoinsFrom, settings.bodyJoinsFully);

    headTurn.step(goal, settings.headSeconds, seconds);
    neckTurn.step(
        goal * (settings.neckShare * joining), settings.neckSeconds, seconds);
    chestTurn.step(
        goal * (settings.chestShare * joining), settings.chestSeconds, seconds);
}

void LivingGaze::advance(float deltaSeconds, const Pose& pose, const Mat4& placement)
{
    constexpr auto longestStep = 1.0 / 120.0;
    constexpr auto mostSteps = 64.0;

    if (deltaSeconds <= 0.f || !canPose(pose))
        return;

    noticeShift(deltaSeconds, pose, placement.inverted());

    auto incoming = pose;
    auto shaper = PoseShaper {*model, incoming};
    auto facing = facingOf(shaper);
    auto head = headOf(shaper, facing);
    auto end = time + static_cast<double>(deltaSeconds);
    auto step = std::max(longestStep, deltaSeconds / mostSteps);

    while (time < end)
    {
        auto next = std::min(time + step, end);
        auto isWaiting = time < headSetsOff;

        if (isWaiting)
            next = std::min(next, headSetsOff);
        else
            headTarget = headGoal(head, facing, next);

        turnHeadToward(headTarget, static_cast<float>(next - time));
        time = next;
    }

    while (nextBlink <= time)
        blink(nextBlink);

    saccades.eraseIf([&](const Saccade& saccade)
                     { return time >= saccade.start + saccade.seconds; });
}

FaceWeights LivingGaze::applyTo(Pose& pose) const
{
    if (amount <= 0.f || !canPose(pose))
        return {};

    auto shaper = PoseShaper {*model, pose};
    auto facing = facingOf(shaper);
    auto head = turnBody(shaper, facing);
    auto looks = eyeAngles(head, facing);

    for (int side = 0; side < 2; ++side)
    {
        const auto& eye = eyes[side];

        if (eye.node < 0)
            continue;

        auto way = turnToLook(looks[side]) * gazeAhead;
        auto aimed = head.turn * turnOnto(gazeAhead, way) * eye.rest;
        shaper.setRotation(
            eye.node, normalize(slerp(shaper.rotationOf(eye.node), aimed, amount)));
    }

    return faceFor(looks);
}

void LivingGaze::blink(double at)
{
    constexpr auto shortestWait = 0.3f;
    constexpr auto longestRandomWait = 3.5f;
    constexpr auto shortestGap = 0.2;

    blinkStart = at;
    hasBlinked = true;
    isDoubleBlink =
        shareFromUnit(doubleBlinks.valueAt(blinkCount)) < settings.doubleBlinkChance;

    auto random = shareFromUnit(blinkTimes.valueAt(blinkCount));
    ++blinkCount;

    if (settings.blinksPerMinute <= 0.f)
    {
        nextBlink = neverBlinks;
        return;
    }

    // Many short waits and a few long ones, 1 on average.
    auto wait = shortestWait
                + (1.f - shortestWait)
                      * std::min(-std::log(std::max(1.f - random, 1e-6f)),
                                 longestRandomWait);
    auto average =
        60.f / settings.blinksPerMinute * (1.f + settings.doubleBlinkChance);
    auto whole = 2.f
                     * (settings.blinkCloseSeconds + settings.blinkHoldSeconds
                        + settings.blinkOpenSeconds)
                 + settings.doubleBlinkGap;
    nextBlink = at + std::max<double>(wait * average, whole + shortestGap);
}

float LivingGaze::getBlink() const
{
    if (!hasBlinked)
        return 0.f;

    auto closing = std::max(settings.blinkCloseSeconds, 1e-3f);
    auto opening = std::max(settings.blinkOpenSeconds, 1e-3f);
    auto opensAt = closing + settings.blinkHoldSeconds;

    auto closedAfter = [&](float seconds)
    {
        if (seconds < opensAt)
            return easedThrough(seconds / closing);

        return 1.f - easedThrough((seconds - opensAt) / opening);
    };

    auto since = static_cast<float>(time - blinkStart);
    auto again = since - (opensAt + opening + settings.doubleBlinkGap);
    return std::max(closedAfter(since), isDoubleBlink ? closedAfter(again) : 0.f);
}

bool LivingGaze::isBlinkingAt(double at) const
{
    auto once = settings.blinkCloseSeconds + settings.blinkHoldSeconds
                + settings.blinkOpenSeconds;
    auto whole = isDoubleBlink ? 2.f * once + settings.doubleBlinkGap : once;
    return hasBlinked && at < blinkStart + whole;
}

void LivingGaze::blinkWithShift(float angle)
{
    auto chance =
        settings.shiftBlinkChance
        * shareBetween(angle, settings.shiftBlinksFrom, settings.shiftBlinksFully);
    auto random = shareFromUnit(shiftBlinks.valueAt(shiftCount));
    ++shiftCount;

    if (random < chance && !isBlinkingAt(time))
        blink(time);
}

FaceWeights LivingGaze::faceFor(const EyeAngles& looks) const
{
    using enum FaceShape;

    constexpr auto narrowest = 1e-3f;

    auto face = FaceWeights {};
    auto closed = getBlink();

    auto shareOf = [&](float angle, float limit)
    { return std::clamp(angle / std::max(limit, narrowest), 0.f, 1.f); };

    for (int side = 0; side < 2; ++side)
    {
        auto isLeft = side == 0;
        const auto& limits = settings.eyeLimits;
        auto outward = isLeft ? looks[side].left : -looks[side].left;
        auto up = shareOf(looks[side].up, limits.up);
        auto down = shareOf(-looks[side].up, limits.down);
        auto lowered = settings.lidsDown * down;

        auto set = [&](FaceShape left, FaceShape right, float weight)
        { face.of(isLeft ? left : right) = amount * weight; };

        set(EyeBlinkLeft, EyeBlinkRight, lowered + (1.f - lowered) * closed);
        set(EyeWideLeft, EyeWideRight, settings.lidsUp * up * (1.f - closed));
        set(EyeLookUpLeft, EyeLookUpRight, up);
        set(EyeLookDownLeft, EyeLookDownRight, down);
        set(EyeLookInLeft, EyeLookInRight, shareOf(-outward, limits.sideways));
        set(EyeLookOutLeft, EyeLookOutRight, shareOf(outward, limits.sideways));
    }

    return face;
}
} // namespace EACPModels
