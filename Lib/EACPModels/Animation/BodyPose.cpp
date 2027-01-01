#include "BodyPose.h"

#include "HumanoidBones.h"
#include "PoseShaper.h"

namespace EACPModels
{
namespace
{
constexpr auto bodyNodeNames = Array<std::string_view, bodyJointCount> {
    "pelvis",     "spine_01",   "spine_02",   "spine_03",   "neck_01",
    "head",       "clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r",
    "lowerarm_l", "lowerarm_r", "hand_l",     "hand_r",     "thigh_l",
    "thigh_r",    "calf_l",     "calf_r",     "foot_l",     "foot_r",
    "ball_l",     "ball_r"};

constexpr auto firstSidedJoint = static_cast<int>(BodyJoint::LeftClavicle);

Quat mirroredTurn(const Quat& turn)
{
    return {turn.x, -turn.y, -turn.z, turn.w};
}

Vec3 mirroredPlace(const Vec3& place)
{
    return {-place.x, place.y, place.z};
}
} // namespace

const Array<BodyJoint, bodyJointCount>& bodyJoints()
{
    static const auto joints = []
    {
        auto all = Array<BodyJoint, bodyJointCount> {};

        for (int i = 0; i < bodyJointCount; ++i)
            all[i] = static_cast<BodyJoint>(i);

        return all;
    }();

    return joints;
}

std::string_view nodeNameOf(BodyJoint joint)
{
    return bodyNodeNames[static_cast<int>(joint)];
}

std::optional<BodyJoint> bodyJointNamed(std::string_view nodeName)
{
    for (auto joint: bodyJoints())
    {
        if (nodeNameOf(joint) == nodeName)
            return joint;
    }

    return {};
}

BodyJoint mirrored(BodyJoint joint)
{
    auto index = static_cast<int>(joint);
    return index < firstSidedJoint ? joint : static_cast<BodyJoint>(index ^ 1);
}

std::optional<BodyJoint> boneEndOf(BodyJoint joint)
{
    switch (joint)
    {
        case BodyJoint::Head:
        case BodyJoint::LeftHand:
        case BodyJoint::RightHand:
        case BodyJoint::LeftBall:
        case BodyJoint::RightBall:
            return {};
        default:
            break;
    }

    auto index = static_cast<int>(joint);
    return static_cast<BodyJoint>(index < firstSidedJoint ? index + 1 : index + 2);
}

std::optional<BodyJoint> parentOf(BodyJoint joint)
{
    switch (joint)
    {
        case BodyJoint::Pelvis:
            return {};
        case BodyJoint::LeftClavicle:
        case BodyJoint::RightClavicle:
            return BodyJoint::UpperSpine;
        case BodyJoint::LeftThigh:
        case BodyJoint::RightThigh:
            return BodyJoint::Pelvis;
        default:
            break;
    }

    auto index = static_cast<int>(joint);
    return static_cast<BodyJoint>(index < firstSidedJoint ? index - 1 : index - 2);
}

BodyPlaces jointPlaces(const BodyRig& rig, const BodyPose& body)
{
    auto result = BodyPlaces {};
    auto carriers = bodyJoints();

    for (auto joint: bodyJoints())
    {
        auto parent = parentOf(joint);

        if (!parent)
        {
            result.of(joint) = body.pelvis;
            continue;
        }

        auto carrier = carriers[static_cast<int>(*parent)];
        result.of(joint) = result.of(carrier);

        if (rig.has(joint))
            result.of(joint) += body.turnOf(carrier)
                                * (rig.positionOf(joint) - rig.positionOf(carrier));
        else
            carriers[static_cast<int>(joint)] = carrier;
    }

    return result;
}

BodyPose mirrored(const BodyPose& body)
{
    auto result = BodyPose {.pelvis = mirroredPlace(body.pelvis)};

    for (auto joint: bodyJoints())
        result.turnOf(mirrored(joint)) = mirroredTurn(body.turnOf(joint));

    return result;
}

Footing mirrored(const Footing& footing)
{
    return {.position = mirroredPlace(footing.position),
            .heading = -footing.heading};
}

BodyRig makeBodyRig(const Model& model, int firstNode)
{
    return makeBodyRig(model, findHumanoidBones(model, firstNode));
}

BodyRig makeBodyRig(const Model& model, const HumanoidBones& bones)
{
    auto rig = BodyRig {};
    auto pose = restPose(model);
    auto rest = PoseShaper {model, pose};

    for (int i = 0; i < bodyJointCount; ++i)
    {
        auto node = bones.nodes[i] < model.nodes.size() ? bones.nodes[i] : -1;
        rig.nodes[i] = node;

        if (node >= 0)
        {
            rig.rotations[i] = rest.rotationOf(node);
            rig.positions[i] = rest.positionOf(node);
        }
    }

    return rig;
}
} // namespace EACPModels
