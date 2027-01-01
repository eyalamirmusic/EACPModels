#pragma once

#include "BodyPose.h"
#include "PoseShaper.h"
#include "StandingLeg.h"

#include "../Maths/CriticalSpring.h"

namespace EACPModels
{
// Angles are in radians, times in seconds, and distances in metres for legs of
// 0.9 m: they grow and shrink with the character.
struct WeightTransferSettings
{
    // From the wish to walk to the moment the first foot leaves the ground. 0 sets
    // off at once, without a transfer of the weight.
    float setOffSeconds = 0.55f;
    // How far the pelvis is by then from midway between the feet, as a share of the
    // way to the standing foot.
    float setOffShift = 0.36f;
    // How far the pelvis goes ahead, and the trunk leans ahead over it.
    float setOffAhead = 0.02f;
    float setOffLean = 0.05f;
    // How far the heel of the foot that is to step comes up before it leaves.
    float heelRise = 0.28f;
    // How long the walk then takes to have all of the weight.
    float handOverSeconds = 0.6f;

    // For a foot that only corrects the stance: how long the weight takes to move
    // off it, how far the pelvis goes, as setOffShift, and how far the heel comes
    // up. The step itself takes adjustStepSeconds, and lifts the foot that far.
    float adjustSeconds = 0.7f;
    float adjustShift = 0.6f;
    float adjustHeelRise = 0.1f;
    float adjustStepSeconds = 0.6f;
    float adjustStepLift = 0.025f;

    // Coming to a stand, the pelvis and the trunk carry on this far over the feet
    // and swing back, a little too far at first. settleSeconds is a whole swing to
    // and fro; the damping is 0 for one that never ends and 1 for no swing back.
    float settleAhead = 0.021f;
    float settleLean = 0.035f;
    float settleSeconds = 1.3f;
    float settleDamping = 0.4f;
};

// Moves the weight of a humanoid over one foot before the other takes the first
// step, and lets the body swing out over its feet as it comes to a stand.
//
// The balls of the feet stay where the pose has them, so it goes after FootKeeper.
// Without a wish or a stop the pose stays exactly as it is.
//
// The poses stand along y and face +z, as BodyFit writes them on a footing of {},
// whichever way the model rests. Keeps the model, which must outlive it.
class WeightTransfer
{
public:
    explicit WeightTransfer(const Model& modelToMove,
                            const WeightTransferSettings& settingsToUse = {},
                            int firstNode = 0);

    // The left foot is 0. The pose is the one the character stands in. While it is
    // setting off already, it goes on from there.
    void setOff(int steppingFoot, const Pose& standing);
    // For one step that corrects the stance: the same, without leaning ahead.
    void makeRoom(int steppingFoot, const Pose& standing);
    bool isSettingOff() const { return phase == Phase::SettingOff; }
    // The weight is over the standing foot.
    bool canStep() const;
    // The foot leaves the ground now.
    void step();
    // Back to where the pose has the weight.
    void stay();

    // The character has come to a stand.
    void settle();

    // For a cut or a teleport.
    void reset();

    // At 30 frames a second and at 120 the motion is the same to within 1 mm.
    void advance(float deltaSeconds);
    void applyTo(Pose& pose) const;

    // How long the character's legs are, for 1 where they are 0.9 m.
    float getScale() const { return scale; }

private:
    enum class Phase
    {
        Idle,
        SettingOff,
        HandingOver
    };

    struct Amounts
    {
        float side = 0.f;
        float ahead = 0.f;
        float heel = 0.f;
    };

    bool canMove() const;
    void shiftFrom(int steppingFoot, const Pose& standing, float shift);
    float shiftSeconds() const;
    Amounts wanted() const;
    void swingOn(float deltaSeconds);
    void raiseHeel(PoseShaper& shaper, StandingLeg& leg, float by) const;

    const Model* model = nullptr;
    WeightTransferSettings settings;
    BodyRig rig;
    float scale = 1.f;

    Phase phase = Phase::Idle;
    float seconds = 0.f;
    int stepping = 0;
    bool isAdjusting = false;
    // To where the pelvis goes, level, in the model's space.
    Vec3 way {};

    CriticalSpring sideX;
    CriticalSpring sideZ;
    CriticalSpring ahead;
    Array<CriticalSpring, 2> heels;

    // The swing of a stop: 1 at the furthest ahead.
    float swing = 0.f;
    float swingSpeed = 0.f;
    float sinceStop = 0.f;
    bool isSwinging = false;
};
} // namespace EACPModels
