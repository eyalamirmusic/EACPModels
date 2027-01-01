#pragma once

#include "BodyPose.h"
#include "BodyRest.h"
#include "Pose.h"
#include "RestAlignment.h"
#include "TakeAnalysis.h"

namespace EACPModels
{
// Puts the poses of one skeleton's takes on a character. The joints of both are
// found as findHumanoidBones does. The two may differ in proportions, in units, in
// how their bones are turned at rest and in the pose they rest in, as a T-pose and
// an A-pose. The limbs, the hands, the feet and the neck point the way the
// performer's did and are rolled as theirs were, while the trunk, the head and the
// toes turn from the character's own bearing as the performer's did from theirs. The
// hips are as high over the soles as the character's legs are longer.
//
// What the two rest poses differ by is worked out from the places of the joints: see
// RestAlignment. They cannot tell the roll of a limb that rests straight, which is
// assumed. Hands are compared by their fingers. Where either has none that
// findFingerRoot finds, its hands are taken to rest in line with the forearm, as far
// as the other's do.
//
// Either may rest facing any way, with any axis up and with its soles at any height:
// see BodyRest. Where that cannot be told, which getSourceRest and getTargetRest
// say, it is taken to face +z with y up and its soles at y = 0.
//
// Joints that either lacks are left out. Keeps the target, which must outlive it.
class BodyFit
{
public:
    // The target's joints are looked for from firstNode on; see makeBodyRig.
    BodyFit(const Model& source, const Model& target, int firstNode = 0);

    // The length of the character's legs over the performer's: the footings of a
    // take travel this much further (see travelledFrom), or the feet slide.
    float getTravelScale() const { return travelScale; }

    const BodyRest& getSourceRest() const { return sourceRest; }
    const BodyRest& getTargetRest() const { return targetRest; }

    // The model's node for the joint, or -1.
    int nodeOf(BodyJoint joint) const { return rig.nodeOf(joint); }

    // Turns the body joints and moves the pelvis so that the body stands on
    // footing, in the space of the target model, whatever the nodes above the
    // pelvis hold. No other node changes.
    //
    // The footing means the same for every target: y is up, a heading of 0 faces +z
    // and the soles stand on its position, in the target's units. So a target that
    // rests facing another way or lying down does not keep that bearing: on a
    // footing of {} it stands upright at the origin and faces +z.
    //
    // To place the character by a node above the pelvis instead, as for a tumble
    // or a scaled character, write with a footing of {} while that node is at
    // rest and move it afterwards.
    void write(Pose& pose, const BodyPose& body, const Footing& footing) const;

    // Where write puts the character's joints, and a point that one carries, in
    // the space of the footing.
    BodyPlaces placesOf(const BodyPose& body) const;
    Vec3 placeOf(const BodyPose& body, const BodyPoint& point) const;

    // Where it is while the character stands in rest on level ground.
    Vec3 restingPlaceOf(const BodyPoint& point) const;

    // The same pose with the character's pelvis moved, as placesOf has it.
    BodyPose shifted(const BodyPose& body, const Vec3& by) const;

    // What the forearm or the shin turns about as the elbow or the knee bends, of
    // length 1.
    Vec3 hingeOf(const BodyPose& body, BodyLimb limb) const;

    // What a limb hits with. The wrist and the ankle are a point at endJointOf.
    // The knuckles are a sixth of the length of the arm from the wrist, or as far
    // along the hand as is given, in the target's units.
    BodyPoint knucklesOf(BodyLimb hand) const;
    BodyPoint knucklesOf(BodyLimb hand, float alongHand) const;
    BodyPoint ballOf(BodyLimb foot) const;
    BodyPoint heelOf(BodyLimb foot) const;
    // Inside the forearm or the shin: at the elbow or the knee for 0, at the wrist
    // or the ankle for 1.
    BodyPoint alongLowerBoneOf(BodyLimb limb, float share) const;

private:
    Vec3 pelvisFor(const BodyPose& body) const;
    BodyPose fitted(const BodyPose& body) const;

    const Model* model = nullptr;
    BodyRest sourceRest;
    BodyRest targetRest;
    // The target's, in the space of its body.
    BodyRig rig;
    // What lays the target's bones as the source's.
    RestAlignment alignment;
    // From each hand to the root of its middle finger, or on along the forearm, of
    // length 1.
    Array<Vec3, 2> handDirections;
    // From the pelvis to between the hip joints.
    Vec3 sourceHips;
    Vec3 targetHips;
    float sourceAnkleHeight = 0.f;
    float targetAnkleHeight = 0.f;
    float travelScale = 1.f;
};
} // namespace EACPModels
