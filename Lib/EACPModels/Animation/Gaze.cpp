#include "Gaze.h"

#include "BoneTurns.h"
#include "LimbSolve.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto bothHands =
    Array<BodyLimb, 2> {BodyLimb::LeftHand, BodyLimb::RightHand};

constexpr auto mostOwnTurn = 0.08f;

Quat facingFromChest(const Vec3& way, const GazeLimits& limits)
{
    constexpr auto letsGoFrom = 2.2f;
    constexpr auto levelEnough = 0.3f;

    auto sideways = std::atan2(way.x, way.z);
    auto level = std::hypot(way.x, way.z);
    auto left =
        (eacp::Maths::pi - std::abs(sideways)) / (eacp::Maths::pi - letsGoFrom);
    auto follows = easedThrough(left) * easedThrough(level / levelEnough);
    auto within = [](float angle, float least, float most)
    { return std::clamp(angle, mostOwnTurn - least, most - mostOwnTurn); };
    auto yaw = within(sideways, limits.sideways, limits.sideways) * follows;
    auto pitch = within(std::atan2(way.y, level), limits.down, limits.up)
                 * easedThrough(left);

    return turnedToHeading(yaw) * Quat::fromAxisAngle({1.f, 0.f, 0.f}, -pitch);
}

// The turn left of the take's own, small and smaller still for a head that is
// turned all the way round.
Quat ownTurnLeft(const Quat& away, float share)
{
    auto angle = 2.f * std::acos(std::clamp(std::abs(away.w), 0.f, 1.f));

    if (angle <= 0.f)
        return {};

    auto kept = mostOwnTurn * std::tanh(share * angle / mostOwnTurn)
                * easedThrough((eacp::Maths::pi - angle) / 1.f);
    return partOf(away, kept / angle);
}

// How freely the shoulders move while the hands stay: not at all at the end of a
// straight arm.
float slackOfArms(const BodyPlaces& places)
{
    constexpr auto enough = 0.1f;
    auto result = 1.f;

    for (auto hand: bothHands)
    {
        auto joints = limbJointsOf(hand);
        auto shoulder = places.of(joints.upper);
        auto elbow = places.of(joints.lower);
        auto wrist = places.of(joints.end);
        auto whole = length(elbow - shoulder) + length(wrist - elbow);

        if (whole > 0.f)
            result = std::min(result, 1.f - length(wrist - shoulder) / whole);
    }

    return easedThrough(result / enough);
}
} // namespace

BodyPoint eyesPoint()
{
    return {.joint = BodyJoint::Head, .offset = {0.f, 0.08f, 0.09f}};
}

BodyPose lookingAt(const BodyFit& fit, const BodyPose& body, const Gaze& gaze)
{
    constexpr auto neckShare = 0.5f;

    auto weight = std::clamp(gaze.weight, 0.f, 1.f);

    if (weight <= 0.f)
        return body;

    auto places = fit.placesOf(body);
    auto chestShare = gaze.chestShare * slackOfArms(places);
    auto result = body;
    const auto& chest = body.turnOf(BodyJoint::UpperSpine);

    auto turnFrom = [&](const Vec3& eyes)
    {
        const auto& own = body.turnOf(BodyJoint::Head);
        auto way = chest.inverse() * normalize(gaze.target - eyes);
        auto toward = chest * facingFromChest(way, gaze.limits);
        auto faced = toward * ownTurnLeft(toward.inverse() * own, gaze.ownMovement);
        return partOf(normalize(slerp(own, faced, weight) * own.inverse()), 1.f);
    };

    auto apply = [&](const Quat& turn)
    {
        auto withChest = partOf(turn, chestShare);

        for (auto joint: {BodyJoint::UpperSpine,
                          BodyJoint::LeftClavicle,
                          BodyJoint::RightClavicle})
            result.turnOf(joint) = normalize(withChest * body.turnOf(joint));

        result.turnOf(BodyJoint::Neck) =
            normalize(partOf(turn, neckShare) * body.turnOf(BodyJoint::Neck));
        result.turnOf(BodyJoint::Head) =
            normalize(turn * body.turnOf(BodyJoint::Head));
    };

    for (int i = 0; i < 2; ++i)
        apply(turnFrom(fit.placeOf(result, eyesPoint())));

    for (auto hand: bothHands)
    {
        auto wrist = BodyPoint {.joint = endJointOf(hand)};
        result = bentToPlace(
                     fit,
                     result,
                     {.limb = hand, .point = wrist, .place = places.of(wrist.joint)},
                     0.f)
                     .body;
    }

    return result;
}
} // namespace EACPModels
