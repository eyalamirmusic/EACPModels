#pragma once

#include "BodyPose.h"
#include "PoseShaper.h"

namespace EACPModels
{
// How an arm hangs from the chest, in radians: ahead of it, out to its own side,
// and how far the elbow bends.
struct ArmAngles
{
    float ahead = 0.f;
    float out = 0.f;
    float elbow = 0.f;
};

// Evens out how far the two arms of a captured walk swing. Each arm keeps its own
// timing: its swing grows or shrinks about its own middle.
//
//     auto balance = ArmBalance {model};
//     for (each moment of the clip)
//         balance.measure(poseThen);
//
//     // each frame
//     balance.applyTo(pose, 0.6f);
//
// The joints are found as findHumanoidBones does, and the model may rest facing any
// way, with any axis up. Without both whole arms and a chest it does nothing. Keeps
// the model, which must outlive it.
class ArmBalance
{
public:
    explicit ArmBalance(const Model& modelToMove, int firstNode = 0);

    void measure(const Pose& pose);

    // The left arm is 0.
    ArmAngles anglesOf(const Pose& pose, int arm) const;
    // The root mean square of each angle about its middle, over what it measured.
    ArmAngles swingOf(int arm) const;

    // At 0 the pose stays exactly as it is, and at 1 both arms swing as far.
    void applyTo(Pose& pose, float amount) const;

private:
    struct Arm
    {
        int upper = -1;
        int lower = -1;
        int hand = -1;
        ArmAngles sum {};
        ArmAngles squares {};
    };

    Quat chestOf(const PoseShaper& shaper) const;
    ArmAngles anglesOf(const PoseShaper& shaper, int arm) const;
    ArmAngles middleOf(int arm) const;
    void turnArm(PoseShaper& shaper, int arm, float amount) const;

    const Model* model = nullptr;
    BodyRig rig;
    bool canBalance = false;
    Array<Arm, 2> arms;
    int count = 0;
};
} // namespace EACPModels
