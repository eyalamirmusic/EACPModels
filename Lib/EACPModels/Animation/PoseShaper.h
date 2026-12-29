#pragma once

#include "Pose.h"

namespace EACPModels
{
// Two bones that bend at one joint, as an arm or a leg: upper turns at its own
// origin, lower at the joint, and end is the wrist or the ankle.
struct Limb
{
    int upper = -1;
    int lower = -1;
    int end = -1;

    // The axis the joint bends about, in each bone's own space.
    Vec3 upperHinge {1.f, 0.f, 0.f};
    Vec3 lowerHinge {1.f, 0.f, 0.f};
};

// hinge is that axis in the model's space, as the model stands in rest:
// upper x lower points along it once the limb bends.
Limb makeLimb(const Model& model, int upper, int lower, int end, const Vec3& hinge);

// Shapes a pose in the model's space rather than bone by bone in each parent's:
// turn a bone, or put a hand or a foot somewhere. Work from the root outward,
// as moving a bone carries all that hangs from it. Nodes above the shaped ones
// need uniform scales. Both outlive the shaper.
class PoseShaper
{
public:
    PoseShaper(const Model& modelToPose, Pose& poseToShape);

    Quat rotationOf(int node) const;
    Vec3 positionOf(int node) const;

    void setRotation(int node, const Quat& rotation);
    void setPosition(int node, const Vec3& position);

    // Turns the node on from how it stands.
    void turn(int node, const Quat& by);

    // Bends the limb so its end is at target, the joint on the side of
    // towardJoint. A target out of reach leaves the limb all but straight.
    void reach(const Limb& limb, const Vec3& target, const Vec3& towardJoint);

private:
    void lay(int node,
             int child,
             const Vec3& hinge,
             const Vec3& along,
             const Vec3& about);

    const Model& model;
    Pose& pose;
};
} // namespace EACPModels
