#pragma once

#include "LimbSolve.h"
#include "PoseShaper.h"

namespace EACPModels
{
struct LegNodes
{
    bool isWhole() const { return thigh >= 0 && calf >= 0 && foot >= 0; }

    int thigh = -1;
    int calf = -1;
    int foot = -1;
};

// A leg as a pose has it, which puts its foot back, or somewhere else, once the
// pelvis has moved. All in the model's space.
struct StandingLeg
{
    StandingLeg() = default;
    // The hinge is what the knee turns about to bend, in the pose.
    StandingLeg(const PoseShaper& shaper,
                const LegNodes& nodesToUse,
                const Vec3& anatomicalHinge);

    bool isSolvable() const;

    // From now on the hip gives way little by little as the leg gets straighter
    // than the pose has it, so that the knee does not snap.
    void yieldSoftly();

    // What brings a hip at this place back to where the leg reaches its foot.
    Vec3 pullOn(const Vec3& hip) const;

    // The foot stays turned as it was.
    void standOn(PoseShaper& shaper) const;

    LegNodes nodes;
    Quat thighRotation;
    Quat calfRotation;
    Quat footRotation;
    BentLimb limb;
    // Where the ankle goes; where the pose has it until changed.
    Vec3 place {};
    float fullLength = 0.f;
    // The most of its length that the leg stretches to before the hip yields.
    float yieldsFrom = 1.f;
};

// The leg of the rig on that side, 0 for the left.
LegNodes legNodesOf(const BodyRig& rig, int side);
StandingLeg standingLegOf(const PoseShaper& shaper, const BodyRig& rig, int side);

// Moves the pelvis as little as brings both hips within reach of their feet.
void keepWithinReach(PoseShaper& shaper,
                     int pelvis,
                     const Array<StandingLeg, 2>& standing);
} // namespace EACPModels
