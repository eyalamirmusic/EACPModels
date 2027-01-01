#pragma once

#include "BodyPose.h"
#include "PoseShaper.h"

#include "../Maths/CriticalSpring.h"
#include "../Maths/SmoothNoise.h"

#include <cstdint>

namespace EACPModels
{
// Angles are in radians, and distances in metres for legs of 0.9 m: they grow and
// shrink with the character.
struct IdleLifeSettings
{
    // At rest; see IdleLife::breathe.
    float breathsPerMinute = 14.f;
    float breathDepth = 1.f;
    // Of each breath. The rest of it breathes out.
    float inhaleShare = 0.38f;
    float restShare = 0.12f;
    // At the top of a breath of depth 1: how far the chest leans back over the
    // lower spine, how much larger it is and how far the clavicles rise.
    float chestLift = 0.06f;
    float chestExpansion = 0.015f;
    float shoulderLift = 0.03f;
    // How far behind the chest the shoulders are, as a share of a breath.
    float shoulderLag = 0.04f;
    // How much deeper or shallower one breath may be than another.
    float breathVariation = 0.15f;
    // How long a new rate or depth takes to settle, in seconds.
    float breathEasing = 2.5f;

    // Seconds from one shift of the weight to the next, on average, and how long
    // one takes.
    float shiftInterval = 7.f;
    float shiftSeconds = 2.2f;
    // The furthest the pelvis goes to either side, tilts and turns.
    float shiftDistance = 0.025f;
    float pelvisTilt = 0.035f;
    float pelvisTurn = 0.04f;
    // How much of the pelvis's tilt and turn the spine takes back.
    float spineCounter = 0.8f;
};

// Keeps a humanoid alive on top of any pose: it breathes and, standing, moves its
// weight from foot to foot. The feet stay where the pose has them and the head
// keeps facing the same way.
//
//     auto life = IdleLife {model, {}, seedOfThisCharacter};
//
//     life.setWeightShift(isWalking ? 0.f : 1.f); // eased by the caller
//     life.advance(deltaSeconds);
//     life.applyTo(pose);
//
// Pass poses it has not been applied to. It goes after whatever makes or blends
// the pose, PoseTransition and held feet included, and before what has to end up
// exactly in place, such as a gaze at a near target or a hand on a handle.
//
// The model's joints are found as findHumanoidBones does. The poses stand along y,
// facing any way, as BodyFit writes them even for a model that rests with another
// axis up. What the model lacks is left out; without both whole legs the weight does
// not shift. Keeps the model, which must outlive it.
class IdleLife
{
public:
    // The same seed gives the same motion. The joints are looked for from
    // firstNode on; see makeBodyRig.
    explicit IdleLife(const Model& modelToMove,
                      const IdleLifeSettings& settingsToUse = {},
                      std::uint64_t seed = 0,
                      int firstNode = 0);

    // Eases towards another rate and depth from where the breath is now. About 35
    // breaths a minute of depth 2.5 is out of breath.
    void breathe(float breathsPerMinute, float depth);

    // Of all of it, from 0 to 1. At 0 the pose stays exactly as it is.
    void setAmount(float amountToUse);
    // Of the weight shift alone, from 0 to 1.
    void setWeightShift(float amountToUse);

    // However the time is divided into steps, the motion is the same to within
    // 0.1 mm.
    void advance(float deltaSeconds);

    void applyTo(Pose& pose) const;

    // 0 when breathed out, 1 at the top of a breath, whatever its depth.
    float getBreath() const;
    float getBreathsPerMinute() const;
    float getBreathDepth() const;

private:
    struct Kept
    {
        int node = -1;
        Quat rotation;
    };

    bool canShiftWeight() const;
    float breathAt(double phase) const;
    Quat turnOf(const PoseShaper& shaper, BodyJoint joint) const;
    Vector<Kept> keptRotations(const PoseShaper& shaper) const;

    void shiftWeight(PoseShaper& shaper, float weight) const;
    void breatheInto(PoseShaper& shaper, Pose& pose) const;
    void expandChest(Pose& pose, float growth) const;

    const Model* model = nullptr;
    IdleLifeSettings settings;
    BodyRig rig;
    // Those it has, from the lowest up.
    Vector<BodyJoint> spine;
    Vector<int> heldByChest;

    SmoothNoise depths;
    SmoothNoise shifts;
    SmoothNoise wandering;
    SmoothNoise swaying;
    SmoothNoise turning;

    float amount = 1.f;
    float weightShift = 1.f;
    float wantedRate = 0.f;
    float wantedDepth = 0.f;
    CriticalSpring rate;
    CriticalSpring depth;
    double breathPhase = 0.0;
    double time = 0.0;
};
} // namespace EACPModels
