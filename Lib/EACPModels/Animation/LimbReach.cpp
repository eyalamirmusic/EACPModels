#include "LimbSolve.h"

#include "BoneTurns.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
LimbTurns turnsToReach(const BentLimb& limb, const Vec3& place)
{
    constexpr auto nearest = 1e-4f;

    auto upper = limb.joint - limb.root;
    auto lower = limb.end - limb.joint;
    auto upperLength = length(upper);
    auto lowerLength = length(lower);

    auto wanted = place - limb.root;
    auto away = std::max(length(wanted), nearest);
    auto along = wanted * (1.f / away);
    auto reached = std::clamp(away,
                              std::abs(upperLength - lowerLength) + nearest,
                              (upperLength + lowerLength) * limb.straightest);

    auto wasAlong = normalize(limb.end - limb.root);
    auto swing = turnOnto(wasAlong, along);
    auto hinge = acrossOr(swing * acrossOr(limb.hinge, wasAlong), along);
    auto side = cross(along, hinge);

    auto forward =
        (upperLength * upperLength - lowerLength * lowerLength + reached * reached)
        / (2.f * reached);
    auto out =
        std::sqrt(std::max(upperLength * upperLength - forward * forward, 0.f));

    auto turnOf = [&](const Vec3& bone, const Vec3& laid)
    {
        auto was = normalize(bone);
        return turnBetween(was, acrossOr(limb.hinge, was), normalize(laid), hinge);
    };

    return {.upper = turnOf(upper, along * forward + side * out),
            .lower = turnOf(lower, along * (reached - forward) - side * out),
            .shortBy = std::abs(away - reached)};
}

Vec3 hingeToBendAbout(const Vec3& upper,
                      const Vec3& lower,
                      const Vec3& anatomical,
                      float firmness)
{
    constexpr auto pull = 0.1f;

    auto bent = cross(normalize(upper), normalize(lower));
    auto backwards = std::min(dot(bent, anatomical), 0.f);
    auto hinge = bent + anatomical * (firmness * (pull - backwards));
    return length(hinge) > 1e-5f ? hinge : anatomical;
}

LimbJointsOfBody limbJointsOf(BodyLimb limb)
{
    auto end = endJointOf(limb);
    auto lower = *parentOf(end);
    return {.upper = *parentOf(lower), .lower = lower, .end = end};
}

LimbReach bentToPlace(const BodyFit& fit,
                      const BodyPose& body,
                      const LimbTarget& target,
                      float firmness)
{
    constexpr auto followingSteps = 8;
    constexpr auto shortestBone = 1e-3f;

    auto joints = limbJointsOf(target.limb);
    auto places = fit.placesOf(body);
    auto point = fit.placeOf(body, target.point);
    auto isOnLowerBone = target.point.joint == joints.lower;
    auto endFollows = target.endFollows || isOnLowerBone;
    auto limb = BentLimb {.root = places.of(joints.upper),
                          .joint = places.of(joints.lower),
                          .end = isOnLowerBone ? point : places.of(joints.end)};
    auto carried = point - limb.end;
    auto upperLength = length(limb.joint - limb.root);
    auto lowerLength = length(limb.end - limb.joint);

    if (upperLength < shortestBone || lowerLength < shortestBone)
        return {.body = body, .shortBy = length(target.place - point)};

    auto stretched = length(limb.end - limb.root) / (upperLength + lowerLength);
    limb.straightest =
        std::lerp(std::max(stretched, straightestReach), straightestReach, firmness);
    limb.hinge = hingeToBendAbout(limb.joint - limb.root,
                                  limb.end - limb.joint,
                                  fit.hingeOf(body, target.limb),
                                  firmness);

    auto turns = turnsToReach(limb, target.place - carried);

    for (int i = 0; endFollows && !isOnLowerBone && i < followingSteps; ++i)
        turns = turnsToReach(limb, target.place - turns.lower * carried);

    auto result = LimbReach {.body = body, .shortBy = turns.shortBy};
    auto turn = [&](BodyJoint joint, const Quat& by)
    { result.body.turnOf(joint) = normalize(by * body.turnOf(joint)); };

    turn(joints.upper, turns.upper);
    turn(joints.lower, turns.lower);

    if (endFollows)
    {
        turn(joints.end, turns.lower);

        if (auto toes = boneEndOf(joints.end))
            turn(*toes, turns.lower);
    }

    return result;
}

LimbReach
    reachedWith(const BodyFit& fit, const BodyPose& body, const LimbTarget& target)
{
    auto place = fit.placeOf(body, target.point);
    auto weight = std::clamp(target.weight, 0.f, 1.f);

    if (weight <= 0.f)
        return {.body = body, .shortBy = length(target.place - place)};

    auto partWay = target;
    partWay.place = lerp(place, target.place, weight);
    auto result = bentToPlace(fit, body, partWay, weight);
    result.shortBy = length(target.place - fit.placeOf(result.body, target.point));
    return result;
}
} // namespace EACPModels
