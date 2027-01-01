#pragma once

#include "BodyPose.h"

namespace EACPModels
{
// Whose names a character's bones carry.
enum class BoneNaming
{
    // No body was found.
    None,
    // nodeNameOf's: "upperarm_l", "calf_l".
    Unreal,
    // "mixamorig:LeftUpLeg", with or without the colon or a number before it.
    Mixamo,
    // "DEF-thigh.L" and "DEF-spine.001", with or without the DEF.
    Rigify,
    // Unity's and VRM's: "LeftUpperLeg", "J_Bip_L_UpperLeg".
    Humanoid,
    // Plain names of BVH files: "LeftUpLeg" and "LeftLeg", or "LeftHip" and
    // "LeftKnee".
    MotionCapture,
    // Known words, but not those of any one of the above.
    Other
};

// A body cannot be posed without its pelvis, its head and whole arms and legs. It
// can without the rest: the spine, the neck, the clavicles and the balls.
bool isEssential(BodyJoint joint);

// Which of a model's nodes are its body joints: found by findHumanoidBones, or
// given by hand.
struct HumanoidBones
{
    HumanoidBones() { nodes.fill(-1); }

    // -1 for a joint that is missing.
    int nodeOf(BodyJoint joint) const { return nodes[static_cast<int>(joint)]; }
    bool has(BodyJoint joint) const { return nodeOf(joint) >= 0; }
    void set(BodyJoint joint, int node) { nodes[static_cast<int>(joint)] = node; }

    Vector<BodyJoint> missing() const;
    Vector<BodyJoint> missingEssentials() const;
    bool canBePosed() const;

    BoneNaming naming = BoneNaming::None;
    Array<int, bodyJointCount> nodes;
};

// Recognises the names of BoneNaming, whatever their case and separators, from
// firstNode on. A body with nodeNameOf's names has only the nodes that carry them
// exactly, wherever they hang. In any other a bone has to hang where the body has
// it, with only nodes of other names between, and nothing is found without a pelvis
// and one whole limb. Of several bodies it is the first.
//
// A single spine joint is the UpperSpine, and of two the other is the LowerSpine.
// Of more than three, those left out keep to the joint they hang from.
HumanoidBones findHumanoidBones(const Model& model, int firstNode = 0);

enum class HandFinger
{
    Index,
    Middle,
    Ring,
    Little
};

// The first joint of a finger of the hand, by the names of BoneNaming: where it
// leaves the palm, past any bone inside that. -1 if the hand has none.
int findFingerRoot(const Model& model, int handNode, HandFinger finger);

// Gives the nodes the names of nodeNameOf, so that all that looks for a body in the
// model finds these bones: for those set by hand. A node that had such a name gets
// "_other" after it. Call it before the model joins another.
void nameBodyNodes(Model& model, const HumanoidBones& bones);
} // namespace EACPModels
