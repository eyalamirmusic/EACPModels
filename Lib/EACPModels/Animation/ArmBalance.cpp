#include "ArmBalance.h"

#include "BodyRest.h"

#include "../Physics/Rotations.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr Array<float ArmAngles::*, 3> armAngles {
    &ArmAngles::ahead, &ArmAngles::out, &ArmAngles::elbow};

constexpr float outwardOf(int arm)
{
    return arm == 0 ? 1.f : -1.f;
}

// Halfway, by ratio, between the two arms. An arm that hardly moves has nothing to
// enlarge.
float evenedBy(float own, float other, float amount)
{
    constexpr auto least = 0.005f;
    constexpr auto most = 1.7f;

    if (own < least || other < least)
        return 1.f;

    return std::clamp(std::pow(other / own, 0.5f * amount), 1.f / most, most);
}
} // namespace

ArmBalance::ArmBalance(const Model& modelToMove, int firstNode)
    : model(&modelToMove)
    , rig(makeStandingRig(modelToMove, firstNode))
{
    using enum BodyJoint;

    arms[0] = {.upper = rig.nodeOf(LeftUpperArm),
               .lower = rig.nodeOf(LeftLowerArm),
               .hand = rig.nodeOf(LeftHand)};
    arms[1] = {.upper = rig.nodeOf(RightUpperArm),
               .lower = rig.nodeOf(RightLowerArm),
               .hand = rig.nodeOf(RightHand)};
    canBalance = rig.has(UpperSpine);

    for (const auto& arm: arms)
        canBalance = canBalance && arm.upper >= 0 && arm.lower >= 0 && arm.hand >= 0;
}

Quat ArmBalance::chestOf(const PoseShaper& shaper) const
{
    return shaper.rotationOf(rig.nodeOf(BodyJoint::UpperSpine))
           * rig.rotationOf(BodyJoint::UpperSpine).inverse();
}

ArmAngles ArmBalance::anglesOf(const PoseShaper& shaper, int arm) const
{
    const auto& nodes = arms[arm];
    auto shoulder = shaper.positionOf(nodes.upper);
    auto elbow = shaper.positionOf(nodes.lower);
    auto upper = normalize(elbow - shoulder);
    auto lower = normalize(shaper.positionOf(nodes.hand) - elbow);
    auto hangs = chestOf(shaper).inverse() * upper;

    return {.ahead = std::atan2(hangs.z, -hangs.y),
            .out = std::atan2(outwardOf(arm) * hangs.x, -hangs.y),
            .elbow = std::acos(std::clamp(dot(upper, lower), -1.f, 1.f))};
}

ArmAngles ArmBalance::anglesOf(const Pose& pose, int arm) const
{
    if (!canBalance || pose.locals.size() < model->nodes.size())
        return {};

    auto looked = pose;
    return anglesOf(PoseShaper {*model, looked}, arm);
}

void ArmBalance::measure(const Pose& pose)
{
    for (int i = 0; i < 2; ++i)
    {
        auto angles = anglesOf(pose, i);

        for (auto angle: armAngles)
        {
            arms[i].sum.*angle += angles.*angle;
            arms[i].squares.*angle += angles.*angle * angles.*angle;
        }
    }

    ++count;
}

ArmAngles ArmBalance::middleOf(int arm) const
{
    auto result = ArmAngles {};

    for (auto angle: armAngles)
        result.*angle =
            arms[arm].sum.*angle / static_cast<float>(std::max(count, 1));

    return result;
}

ArmAngles ArmBalance::swingOf(int arm) const
{
    auto result = ArmAngles {};
    auto middle = middleOf(arm);

    for (auto angle: armAngles)
    {
        auto square =
            arms[arm].squares.*angle / static_cast<float>(std::max(count, 1));
        result.*angle =
            std::sqrt(std::max(square - middle.*angle * middle.*angle, 0.f));
    }

    return result;
}

void ArmBalance::applyTo(Pose& pose, float amount) const
{
    if (!canBalance || count == 0 || amount <= 0.f
        || pose.locals.size() < model->nodes.size())
        return;

    auto shaper = PoseShaper {*model, pose};

    for (int i = 0; i < 2; ++i)
        turnArm(shaper, i, std::min(amount, 1.f));
}

void ArmBalance::turnArm(PoseShaper& shaper, int arm, float amount) const
{
    const auto& nodes = arms[arm];
    auto own = swingOf(arm);
    auto other = swingOf(1 - arm);
    auto middle = middleOf(arm);
    auto angles = anglesOf(shaper, arm);
    auto further = [&](float ArmAngles::* angle)
    {
        auto by = evenedBy(own.*angle, other.*angle, amount);
        return (angles.*angle - middle.*angle) * (by - 1.f);
    };

    // An arm that hangs down comes ahead as it turns about -x, and the left one
    // goes out as it turns about z.
    auto turn = chestOf(shaper)
                * Vec3 {-further(&ArmAngles::ahead),
                        0.f,
                        outwardOf(arm) * further(&ArmAngles::out)};
    shaper.turn(nodes.upper, Physics::fromRotationVector(turn));

    // From straight rather than from its middle, so that it never bends backwards.
    auto elbow = shaper.positionOf(nodes.lower);
    auto upper = normalize(elbow - shaper.positionOf(nodes.upper));
    auto lower = normalize(shaper.positionOf(nodes.hand) - elbow);
    auto hinge = cross(upper, lower);
    auto bent = length(hinge);

    if (bent < 1e-4f)
        return;

    auto by = evenedBy(own.elbow, other.elbow, amount);
    shaper.turn(
        nodes.lower,
        Quat::fromAxisAngle(hinge * (1.f / bent), angles.elbow * (by - 1.f)));
}
} // namespace EACPModels
