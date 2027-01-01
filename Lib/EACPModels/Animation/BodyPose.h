#pragma once

#include "Footwork.h"

#include "../Model/Model.h"

#include <optional>
#include <string_view>

namespace EACPModels
{
// The joints a motion-capture take moves, each after the one it hangs from.
enum class BodyJoint
{
    Pelvis,
    LowerSpine,
    MiddleSpine,
    UpperSpine,
    Neck,
    Head,
    LeftClavicle,
    RightClavicle,
    LeftUpperArm,
    RightUpperArm,
    LeftLowerArm,
    RightLowerArm,
    LeftHand,
    RightHand,
    LeftThigh,
    RightThigh,
    LeftCalf,
    RightCalf,
    LeftFoot,
    RightFoot,
    LeftBall,
    RightBall
};

inline constexpr auto bodyJointCount = 22;

const Array<BodyJoint, bodyJointCount>& bodyJoints();

// The name of the joint's node in this library's own characters: "pelvis",
// "upperarm_l". For others see findHumanoidBones.
std::string_view nodeNameOf(BodyJoint joint);
std::optional<BodyJoint> bodyJointNamed(std::string_view nodeName);

// The same joint on the other side; those of the trunk are their own.
BodyJoint mirrored(BodyJoint joint);

// The joint that the bone starting at this one leads to: the lower spine for
// the pelvis, none for the head, the hands and the balls of the feet.
std::optional<BodyJoint> boneEndOf(BodyJoint joint);

// The joint that this one hangs from; none for the pelvis.
std::optional<BodyJoint> parentOf(BodyJoint joint);

// How a body stands, whatever skeleton it is written to, in the space of the
// footing under it: x to the left, y up and z ahead.
struct BodyPose
{
    Quat& turnOf(BodyJoint joint) { return turns[static_cast<int>(joint)]; }
    const Quat& turnOf(BodyJoint joint) const
    {
        return turns[static_cast<int>(joint)];
    }

    // Of the pelvis, in metres.
    Vec3 pelvis {};

    // How far each joint is turned from the rest pose, which faces +z: about
    // the body's axes, not the bone's, and with its parents' turns included.
    Array<Quat, bodyJointCount> turns {};
};

// The left and the right swapped, as in a mirror that stands along the body.
BodyPose mirrored(const BodyPose& body);

// The world mirrored in x: a path to the left goes as far to the right.
Footing mirrored(const Footing& footing);

// A model's body joints as they stand in rest, in the model's space.
struct BodyRig
{
    int nodeOf(BodyJoint joint) const { return nodes[static_cast<int>(joint)]; }
    bool has(BodyJoint joint) const { return nodeOf(joint) >= 0; }

    const Quat& rotationOf(BodyJoint joint) const
    {
        return rotations[static_cast<int>(joint)];
    }

    const Vec3& positionOf(BodyJoint joint) const
    {
        return positions[static_cast<int>(joint)];
    }

    // -1 for the joints the model lacks.
    Array<int, bodyJointCount> nodes;
    Array<Quat, bodyJointCount> rotations;
    Array<Vec3, bodyJointCount> positions;
};

struct HumanoidBones;

BodyRig makeBodyRig(const Model& model, const HumanoidBones& bones);

// With the bones that findHumanoidBones finds from firstNode on, for a character
// that joined a model others are in (see AppendedIndices).
BodyRig makeBodyRig(const Model& model, int firstNode = 0);

struct BodyPlaces
{
    Vec3& of(BodyJoint joint) { return places[static_cast<int>(joint)]; }
    const Vec3& of(BodyJoint joint) const { return places[static_cast<int>(joint)]; }

    Array<Vec3, bodyJointCount> places;
};

// A point of the body that a joint carries, as the knuckles or the breastbone.
struct BodyPoint
{
    BodyJoint joint = BodyJoint::Pelvis;
    // From the joint while the body stands in rest: x to the left, y up, z ahead.
    Vec3 offset {};
};

// Where the joints of a body with the rig's proportions are, in the space of the
// footing under it. A joint the rig lacks is where the one it hangs from is.
BodyPlaces jointPlaces(const BodyRig& rig, const BodyPose& body);
} // namespace EACPModels
