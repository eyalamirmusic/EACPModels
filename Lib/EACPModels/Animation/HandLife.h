#pragma once

#include "HandShape.h"
#include "PoseShaper.h"

#include "../Maths/CriticalSpring.h"
#include "../Maths/SmoothNoise.h"

#include <cstdint>
#include <optional>

namespace EACPModels
{
struct HumanoidBones;

// Angles are in radians, times in seconds and distances in the model's own units,
// taken to be metres. The defaults are tuned by eye, not measured.
struct HandLifeSettings
{
    // About how long a finger takes to a new shape, and how long after the one
    // before it each sets off, the index first. The thumb goes with the ring
    // finger.
    float shapeSeconds = 0.3f;
    float fingerLag = 0.03f;

    // How far a finger drifts at its knuckle, and about how long it takes from one
    // place to the next.
    float drift = 0.035f;
    float driftInterval = 2.6f;

    // How much more one hand bends than the other, as a share of each bend, and how
    // much one finger differs from what the shape says. Less in a tight shape.
    float handDifference = 0.1f;
    float fingerDifference = 0.03f;

    // How far the knuckles give for each metre a second that the hand moves towards
    // its palm or its thumb, as the shoulder sees it; never further than swingLimit.
    // swingSeconds is about how long they take to.
    float swingGive = 0.07f;
    float swingLimit = 0.14f;
    float swingSeconds = 0.18f;

    // No joint of a finger ever bends back further than this from straight.
    float furthestBack = 0.12f;
};

// Gives the hands of a character fingers that look alive, for motion that has none:
// each hand has a shape, its fingers drift a little in it and they open and close
// slightly as the arm swings.
//
//     auto hands = HandLife {model, {}, seedOfThisCharacter};
//
//     hands.setShape(HandSide::Right, looseGrip()); // relaxed until then
//     hands.advance(deltaSeconds, pose);
//     hands.applyTo(pose);
//
// It turns the finger joints only, and replaces what the pose has for them. So it
// can go anywhere after what makes or blends the whole pose, PoseTransition
// included, and may share a frame with IdleLife, LivingGaze and held feet in any
// order. advance only looks at how the arms move.
//
// Joints are called thumb_01_l to thumb_03_l, and so on for index, middle, ring and
// pinky, with _r on the right, below hand_l and hand_r. The bones may have any local
// axes: which way a finger bends comes from how the hand stands in rest. A finger is
// shaped up to the first joint it lacks, and a hand needs the first joints of two of
// them. Keeps the model, which must outlive it.
class HandLife
{
public:
    // The same seed gives the same motion. The joints are looked for from
    // firstNode on; see makeBodyRig.
    explicit HandLife(const Model& modelToMove,
                      const HandLifeSettings& settingsToUse = {},
                      std::uint64_t seed = 0,
                      int firstNode = 0);

    // May be called every frame. The fingers ease to it from wherever they are.
    void setShape(HandSide side, const HandShape& shape);
    void setShape(const HandShape& shape);

    // Puts the fingers in the shapes last asked for at once, for a first frame or
    // a cut.
    void settle();

    // Of all of it, from 0 to 1. At 0 the pose keeps the fingers it has.
    void setAmount(HandSide side, float amountToUse);
    void setAmount(float amountToUse);

    // At 30 frames a second and at 120 each joint is the same to within 0.5
    // degrees, for an arm that swings as in a walk and shapes set at the same
    // moments.
    void advance(float deltaSeconds, const Pose& pose);

    void applyTo(Pose& pose) const;

private:
    static constexpr auto fingerCount = 5;
    static constexpr auto jointCount = 3;

    // The bends of the three joints and the turn to the side.
    using Angles = Array<float, jointCount + 1>;
    using HandAngles = Array<Angles, fingerCount>;

    struct Joint
    {
        int node = -1;
        Quat rest;
        // In the joint's own space.
        Vec3 bendAxis {};
        float restBend = 0.f;
    };

    struct Finger
    {
        bool has(int joint) const { return joints[joint].node >= 0; }

        Array<Joint, jointCount> joints;
        // The first joint turns to the side as well, about axes of the hand, which
        // are kept in the joint's own space.
        Vec3 sideAxis {};
        float restSide = 0.f;
        float difference = 0.f;
        SmoothNoise bendDrift = SmoothNoise {};
        SmoothNoise sideDrift = SmoothNoise {};
    };

    struct Motion
    {
        void setOff(const Angles& angles, double at);
        void advance(double from, float seconds, float smoothTime);
        void settle();

        Array<CriticalSpring, jointCount + 1> springs;
        Angles target {};
        Angles next {};
        std::optional<double> start;
    };

    struct Hand
    {
        int node = -1;
        int shoulder = -1;
        // Across the palm and to the thumb's side, in the hand's own space.
        Vec3 palm {};
        Vec3 thumbSide {};

        Array<Finger, fingerCount> fingers;
        Array<Motion, fingerCount> motions;

        HandShape shape;
        CriticalSpring looseness;

        std::optional<Vec3> place;
        Array<CriticalSpring, 3> velocity;
        float give = 0.f;

        float amount = 1.f;
    };

    static HandAngles anglesOf(const HandShape& shape);

    Hand& handOn(HandSide side) { return hands[static_cast<int>(side)]; }

    Hand makeHand(const PoseShaper& rest,
                  const HumanoidBones& bones,
                  HandSide side,
                  int firstNode) const;
    void addDifferences(Hand& hand, HandSide side, std::uint64_t seed) const;
    void feelSwing(Hand& hand, float deltaSeconds, const PoseShaper& shaper) const;
    Angles livingAngles(const Hand& hand, int finger) const;
    void shapeFinger(Pose& pose,
                     const Finger& finger,
                     const Angles& angles,
                     float amount) const;

    const Model* model = nullptr;
    HandLifeSettings settings;
    Array<Hand, 2> hands;
    double time = 0.0;
};
} // namespace EACPModels
