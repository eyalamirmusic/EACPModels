#pragma once

#include "LimbReach.h"

namespace EACPModels
{
struct LimbJointsOfBody
{
    BodyJoint upper = BodyJoint::LeftUpperArm;
    BodyJoint lower = BodyJoint::LeftLowerArm;
    BodyJoint end = BodyJoint::LeftHand;
};

LimbJointsOfBody limbJointsOf(BodyLimb limb);

// Where the joints of a limb are.
struct BentLimb
{
    Vec3 root {};
    Vec3 joint {};
    Vec3 end {};
    // What the joint turns about to bend, of any length.
    Vec3 hinge {};
    // The most of its length that it stretches to.
    float straightest = 1.f;
};

// What to turn its bones by, from how they are.
struct LimbTurns
{
    Quat upper {};
    Quat lower {};
    float shortBy = 0.f;
};

LimbTurns turnsToReach(const BentLimb& limb, const Vec3& place);

// Where the limb bends already, but the way the joint can where it is all but
// straight, or bent past it, as far as the firmness from 0 to 1 says.
Vec3 hingeToBendAbout(const Vec3& upper,
                      const Vec3& lower,
                      const Vec3& anatomical,
                      float firmness);

// Brings the point to the target's place whatever its weight. A limb that is
// straighter than straightestReach stays so at a firmness of 0, and is bent as
// far as that at 1.
LimbReach bentToPlace(const BodyFit& fit,
                      const BodyPose& body,
                      const LimbTarget& target,
                      float firmness);
} // namespace EACPModels
