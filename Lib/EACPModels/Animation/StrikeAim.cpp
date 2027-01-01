#include "StrikeAim.h"

#include "BoneTurns.h"
#include "FootPlacing.h"
#include "LimbSolve.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
// Bends the trunk about the lowest joint of the spine, so that the shoulder goes
// that way. The hand and the head stay turned as they are.
BodyPose leaned(const BodyFit& fit,
                const BodyPose& body,
                BodyLimb hand,
                const Vec3& shoulderBy,
                float& angleLeft)
{
    auto places = fit.placesOf(body);
    auto shoulder = places.of(limbJointsOf(hand).upper);
    auto trunk = shoulder - places.of(BodyJoint::LowerSpine);
    auto height = length(trunk);

    if (height <= 0.f)
        return body;

    auto axis = cross(trunk, shoulderBy) * (1.f / (height * height));
    auto angle = std::min(length(axis), angleLeft);
    angleLeft -= angle;

    auto lean = Quat::fromAxisAngle(axis, angle);
    auto result = body;
    auto turn = [&](BodyJoint joint, float share)
    { result.turnOf(joint) = normalize(partOf(lean, share) * body.turnOf(joint)); };

    turn(BodyJoint::LowerSpine, 1.f / 3.f);
    turn(BodyJoint::MiddleSpine, 2.f / 3.f);
    turn(BodyJoint::Neck, 0.5f);

    for (auto joint: {BodyJoint::UpperSpine,
                      BodyJoint::LeftClavicle,
                      BodyJoint::RightClavicle,
                      BodyJoint::LeftUpperArm,
                      BodyJoint::RightUpperArm,
                      BodyJoint::LeftLowerArm,
                      BodyJoint::RightLowerArm,
                      endJointOf(mirrored(hand))})
        turn(joint, 1.f);

    return result;
}

LimbReach punchedTo(const BodyFit& fit,
                    const BodyPose& body,
                    const LimbTarget& target,
                    float firmness)
{
    constexpr auto rounds = 12;
    constexpr auto furthestLean = 0.3f;
    // The shoulder goes less far than asked, as the spine bends bit by bit.
    constexpr auto spineGain = 1.5f;
    constexpr auto closeEnough = 1e-4f;

    auto angleLeft = furthestLean;
    auto trunk = body;
    auto result = bentToPlace(fit, trunk, target, firmness);

    for (int i = 0; i < rounds && result.shortBy > closeEnough; ++i)
    {
        auto left = target.place - fit.placeOf(result.body, target.point);
        trunk = leaned(fit, trunk, target.limb, left * spineGain, angleLeft);
        result = bentToPlace(fit, trunk, target, firmness);
    }

    return result;
}

LimbReach kickedTo(const BodyFit& fit,
                   const BodyPose& body,
                   const LimbTarget& target,
                   float firmness)
{
    constexpr auto furthestShift = 0.15f;

    auto standing = mirrored(target.limb);
    auto ball = fit.ballOf(standing);
    auto placed = placeFeet(fit,
                            body,
                            {FootGoal {.foot = target.limb,
                                       .point = target.point,
                                       .place = target.place,
                                       .firmness = firmness},
                             FootGoal {.foot = standing,
                                       .point = ball,
                                       .place = fit.placeOf(body, ball),
                                       .firmness = firmness}},
                            furthestShift);
    return {.body = placed.body, .shortBy = placed.shortBy[0]};
}

// The same time a loop earlier or later, whichever is nearest to the contact.
float timeAboutContact(float time, float contact, float loop)
{
    return loop > 0.f ? contact + std::remainder(time - contact, loop) : time;
}
} // namespace

float aimWeightAt(const LimbStrike& strike, float time)
{
    auto share = [](float part, float whole)
    { return whole > 0.f ? easedThrough(part / whole) : (part > 0.f ? 1.f : 0.f); };

    return time <= strike.contact
               ? 1.f - share(strike.contact - time, strike.contact - strike.start)
               : 1.f - share(time - strike.contact, strike.end - strike.contact);
}

AimedMoment aimedAt(const HeldFeet& performer,
                    const BodyMoment& held,
                    float time,
                    const StrikeAim& aim)
{
    return aimedAt(performer, held, held.body, time, aim);
}

AimedMoment aimedAt(const HeldFeet& performer,
                    const BodyMoment& held,
                    const BodyPose& moved,
                    float time,
                    const StrikeAim& aim)
{
    const auto& performance = performer.getPerformance();
    const auto& fit = performance.getFit();
    const auto& strike = aim.strike;
    auto scale = performance.getCharacterScale();
    auto result = AimedMoment {.moment = {.footing = held.footing, .body = moved}};
    result.weight = aimWeightAt(
        strike, timeAboutContact(time, strike.contact, performance.getLoopLength()));

    if (result.weight <= 0.f)
        return result;

    auto placeIn = [&](const BodyMoment& moment)
    { return moment.footing.toWorld(fit.placeOf(moment.body, aim.point) * scale); };

    auto off = aim.target - placeIn(performer.at(strike.contact).moment);

    if (auto distance = length(off); distance > aim.furthest)
    {
        off = off * (aim.furthest / distance);
        result.isCapped = true;
    }

    auto place = placeIn(held) + off * result.weight;
    auto target = LimbTarget {.limb = strike.limb,
                              .point = aim.point,
                              .place = held.footing.toLocal(place) * (1.f / scale)};
    auto reached = isHand(strike.limb) ? punchedTo(fit, moved, target, result.weight)
                                       : kickedTo(fit, moved, target, result.weight);

    result.moment.body = reached.body;
    result.shortBy = reached.shortBy * scale;
    return result;
}
} // namespace EACPModels
