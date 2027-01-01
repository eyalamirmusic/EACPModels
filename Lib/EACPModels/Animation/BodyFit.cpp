#include "BodyFit.h"

#include "BoneTurns.h"
#include "PoseShaper.h"

namespace EACPModels
{
namespace
{
constexpr auto bothLegs = Array<Array<BodyJoint, 3>, 2> {
    {BodyJoint::LeftThigh, BodyJoint::LeftCalf, BodyJoint::LeftFoot},
    {BodyJoint::RightThigh, BodyJoint::RightCalf, BodyJoint::RightFoot}};

bool isOfTrunk(BodyJoint joint)
{
    return joint <= BodyJoint::UpperSpine;
}

// Lays the target's bone along the source's. It leads to the next joint down
// that both have.
Quat alignmentOf(const BodyRig& source, const BodyRig& target, BodyJoint joint)
{
    if (isOfTrunk(joint) || !source.has(joint) || !target.has(joint))
        return {};

    for (auto end = boneEndOf(joint); end; end = boneEndOf(*end))
    {
        if (source.has(*end) && target.has(*end))
            return turnOnto(target.positionOf(*end) - target.positionOf(joint),
                            source.positionOf(*end) - source.positionOf(joint));
    }

    return {};
}

bool hasLegs(const BodyRig& rig)
{
    for (const auto& leg: bothLegs)
    {
        for (auto joint: leg)
        {
            if (!rig.has(joint))
                return false;
        }
    }

    return rig.has(BodyJoint::Pelvis);
}

float legLengthOf(const BodyRig& rig)
{
    auto total = 0.f;

    for (const auto& leg: bothLegs)
        total += length(rig.positionOf(leg[1]) - rig.positionOf(leg[0]))
                 + length(rig.positionOf(leg[2]) - rig.positionOf(leg[1]));

    return total * 0.5f;
}

float ankleHeightOf(const BodyRig& rig)
{
    return (rig.positionOf(BodyJoint::LeftFoot).y
            + rig.positionOf(BodyJoint::RightFoot).y)
           * 0.5f;
}

Vec3 pelvisToHips(const BodyRig& rig)
{
    return (rig.positionOf(BodyJoint::LeftThigh)
            + rig.positionOf(BodyJoint::RightThigh))
               * 0.5f
           - rig.positionOf(BodyJoint::Pelvis);
}

BodyJoint sidedJoint(BodyLimb limb, BodyJoint left)
{
    auto isLeft = limb == BodyLimb::LeftHand || limb == BodyLimb::LeftFoot;
    return isLeft ? left : mirrored(left);
}

// Along the forearm for a hand without fingers.
Vec3 handDirectionOf(const Model& model, const BodyRig& rig, BodyLimb hand)
{
    auto wrist = endJointOf(hand);

    if (!rig.has(wrist))
        return {};

    auto name = std::string_view {hand == BodyLimb::LeftHand ? "middle_01_l"
                                                             : "middle_01_r"};

    for (auto child: model.nodes[rig.nodeOf(wrist)].children)
    {
        if (model.nodes[child].name == name)
            return normalize(rig.rotationOf(wrist)
                             * model.nodes[child].local.translation);
    }

    return normalize(rig.positionOf(wrist)
                     - rig.positionOf(sidedJoint(hand, BodyJoint::LeftLowerArm)));
}
} // namespace

BodyFit::BodyFit(const Model& source, const Model& target, int firstNode)
    : model(&target)
    , rig(makeBodyRig(target, firstNode))
{
    auto performer = makeBodyRig(source);

    for (auto joint: bodyJoints())
    {
        auto index = static_cast<int>(joint);
        alignments[index] = alignmentOf(performer, rig, joint);

        if (!performer.has(joint))
            rig.nodes[index] = -1;
    }

    for (auto hand: {BodyLimb::LeftHand, BodyLimb::RightHand})
        handDirections[static_cast<int>(hand)] = handDirectionOf(target, rig, hand);

    if (!hasLegs(performer) || !hasLegs(rig))
        return;

    travelScale = legLengthOf(rig) / legLengthOf(performer);
    sourceAnkleHeight = ankleHeightOf(performer);
    targetAnkleHeight = ankleHeightOf(rig);
    sourceHips = pelvisToHips(performer);
    targetHips = pelvisToHips(rig);
}

Vec3 BodyFit::pelvisFor(const BodyPose& body) const
{
    const auto& turn = body.turnOf(BodyJoint::Pelvis);
    auto overAnkles =
        body.pelvis + turn * sourceHips - Vec3 {0.f, sourceAnkleHeight, 0.f};

    return overAnkles * travelScale + Vec3 {0.f, targetAnkleHeight, 0.f}
           - turn * targetHips;
}

BodyPose BodyFit::fitted(const BodyPose& body) const
{
    auto result = BodyPose {.pelvis = pelvisFor(body)};

    for (auto joint: bodyJoints())
        result.turnOf(joint) =
            body.turnOf(joint) * alignments[static_cast<int>(joint)];

    return result;
}

void BodyFit::write(Pose& pose, const BodyPose& body, const Footing& footing) const
{
    auto shaper = PoseShaper {*model, pose};
    auto ahead = Quat::fromAxisAngle({0.f, 1.f, 0.f}, footing.heading);
    auto standing = fitted(body);

    if (rig.has(BodyJoint::Pelvis))
        shaper.setPosition(rig.nodeOf(BodyJoint::Pelvis),
                           footing.toWorld(standing.pelvis));

    for (auto joint: bodyJoints())
    {
        if (rig.has(joint))
            shaper.setRotation(rig.nodeOf(joint),
                               ahead * standing.turnOf(joint)
                                   * rig.rotationOf(joint));
    }
}

BodyPlaces BodyFit::placesOf(const BodyPose& body) const
{
    return jointPlaces(rig, fitted(body));
}

Vec3 BodyFit::placeOf(const BodyPose& body, const BodyPoint& point) const
{
    auto standing = fitted(body);
    return jointPlaces(rig, standing).of(point.joint)
           + standing.turnOf(point.joint) * point.offset;
}

Vec3 BodyFit::restingPlaceOf(const BodyPoint& point) const
{
    return rig.positionOf(point.joint) + point.offset;
}

BodyPose BodyFit::shifted(const BodyPose& body, const Vec3& by) const
{
    auto result = body;
    result.pelvis += by * (1.f / travelScale);
    return result;
}

Vec3 BodyFit::hingeOf(const BodyPose& body, BodyLimb limb) const
{
    auto lower = *parentOf(endJointOf(limb));
    auto upper = *parentOf(lower);
    auto bendsToward = Vec3 {0.f, 0.f, isHand(limb) ? 1.f : -1.f};
    auto bone = rig.positionOf(lower) - rig.positionOf(upper);
    return body.turnOf(upper) * alignments[static_cast<int>(upper)]
           * normalize(cross(bone, bendsToward));
}

BodyPoint BodyFit::knucklesOf(BodyLimb hand, float alongHand) const
{
    return {.joint = endJointOf(hand),
            .offset = handDirections[static_cast<int>(hand)] * alongHand};
}

BodyPoint BodyFit::ballOf(BodyLimb foot) const
{
    return {.joint = sidedJoint(foot, BodyJoint::LeftBall)};
}

BodyPoint BodyFit::heelOf(BodyLimb foot) const
{
    constexpr auto behindAnkle = 0.35f;

    auto ankle = endJointOf(foot);
    auto offset =
        (rig.positionOf(ankle) - rig.positionOf(ballOf(foot).joint)) * behindAnkle;
    offset.y = -rig.positionOf(ankle).y;
    return {.joint = ankle, .offset = offset};
}

BodyPoint BodyFit::alongLowerBoneOf(BodyLimb limb, float share) const
{
    auto end = endJointOf(limb);
    auto lower = *parentOf(end);
    return {.joint = lower,
            .offset = (rig.positionOf(end) - rig.positionOf(lower)) * share};
}
} // namespace EACPModels
