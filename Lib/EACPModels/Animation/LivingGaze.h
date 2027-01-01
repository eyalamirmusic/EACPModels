#pragma once

#include "BodyPose.h"
#include "FaceWeights.h"
#include "Gaze.h"
#include "PoseShaper.h"

#include "../Maths/CriticalSpring.h"
#include "../Maths/SmoothNoise.h"

#include <cstdint>
#include <optional>
#include <string>

namespace EACPModels
{
// How far a look goes to the left of straight ahead, and how far up.
struct LookAngles
{
    LookAngles operator+(const LookAngles& other) const;
    LookAngles operator-(const LookAngles& other) const;
    LookAngles operator*(float factor) const;

    float size() const;

    float left = 0.f;
    float up = 0.f;
};

// Angles are in radians, times in seconds and distances in the model's own units,
// taken to be metres. The defaults are tuned by eye, not measured.
struct LivingGazeSettings
{
    std::string leftEye = "eye_l";
    std::string rightEye = "eye_r";

    // A jump of the eyes takes saccadeSeconds and saccadeSecondsPerRadian more for
    // each radian, but never more than longestSaccade.
    float saccadeSeconds = 0.02f;
    float saccadeSecondsPerRadian = 0.13f;
    float longestSaccade = 0.12f;
    // The eyes follow a target that moves slower than this, in radians a second,
    // and jump after a faster one.
    float pursuitSpeed = 1.75f;
    // How far each eye turns in its socket.
    GazeLimits eyeLimits {.sideways = 0.6f, .up = 0.45f, .down = 0.55f};
    // A nearer target is looked at as if it were this far away.
    float nearestFocus = 0.12f;

    // How long after the eyes the head sets off, and about how long the springs
    // of the head, the neck and the chest take.
    float headDelay = 0.08f;
    float headSeconds = 0.22f;
    float neckSeconds = 0.3f;
    float chestSeconds = 0.45f;
    // From the chest as the pose has it.
    GazeLimits headLimits {};
    // Up to this angle the eyes move alone. Of what is beyond, the head takes this
    // share, or more if the eyes would be left turned further than is comfortable.
    float eyesAlone = 0.17f;
    float headShare = 0.9f;
    float comfortableEyes = 0.35f;
    // How much of the head's turn the neck and the chest take on. They join in
    // from the first of these angles and take their whole share at the second.
    float neckShare = 0.4f;
    float chestShare = 0.12f;
    float bodyJoinsFrom = 0.2f;
    float bodyJoinsFully = 0.9f;

    // While the eyes rest on something, they make tiny jumps around it, this often
    // on average and up to this far along either axis.
    float fixationInterval = 0.9f;
    float fixationSize = 0.004f;

    // Without a target: how often the look moves on average, how far it gets to
    // either side and up or down, and how much of it the head joins in.
    float glanceInterval = 2.2f;
    float glanceSideways = 0.16f;
    float glanceUpDown = 0.06f;
    float glanceHeadShare = 0.25f;
    float glanceDistance = 3.f;

    // On average while the gaze is steady, double ones counted twice. 0 for none.
    float blinksPerMinute = 15.f;
    float blinkCloseSeconds = 0.07f;
    float blinkHoldSeconds = 0.04f;
    float blinkOpenSeconds = 0.17f;
    float doubleBlinkChance = 0.1f;
    float doubleBlinkGap = 0.06f;
    // How likely a gaze shift is to come with a blink: never up to the first of
    // these angles, and this likely from the second one on.
    float shiftBlinkChance = 0.6f;
    float shiftBlinksFrom = 0.35f;
    float shiftBlinksFully = 1.2f;

    // How far the upper lids have come down when the eyes look down as far as they
    // can, and how much wider they open when the eyes look up.
    float lidsDown = 0.4f;
    float lidsUp = 0.3f;
};

// Makes a character look at things as people do: the eyes jump to a target, the
// head follows and the eyes turn back in it to stay on the target, and the neck
// and the chest join in when it is far to the side. The eyes are never quite
// still, and they blink. Without a target the character looks about ahead of it.
//
//     auto gaze = LivingGaze {model, {}, seedOfThisCharacter};
//     auto morphs = FaceMorphs {model};
//
//     gaze.lookAt(ballInWorld); // or gaze.lookAround()
//     gaze.advance(deltaSeconds, pose, placementOfCharacter);
//     morphs.addTo(pose, gaze.applyTo(pose));
//
// Each frame, pass the same pose to both, one it has not been applied to. It goes
// after PoseTransition, held feet and IdleLife, all of which move the head. The
// arms go along with the chest, so what has to put a hand in place comes later.
//
// The body joints are found as findHumanoidBones does, and each eye looks straight
// ahead of the body in rest, whichever way that faces. The poses stand along y, as
// BodyFit writes them even for a model that rests with another axis up. What the
// model lacks is left out. Keeps the model, which must outlive it.
class LivingGaze
{
public:
    // The same seed gives the same motion. The joints are looked for from
    // firstNode on; see makeBodyRig.
    explicit LivingGaze(const Model& modelToMove,
                        const LivingGazeSettings& settingsToUse = {},
                        std::uint64_t seed = 0,
                        int firstNode = 0);

    // May be called every frame, for a target that moves. Takes effect in the next
    // advance, from wherever the eyes and the head are by then.
    void lookAt(const Vec3& targetInWorld);
    void lookAround();

    // Of all of it, from 0 to 1. At 0 the pose stays exactly as it is and the
    // weights are 0.
    void setAmount(float amountToUse);

    // The placement takes the model's space to the world's, without shear. At 30
    // frames a second and at 120 the looks are the same to within 0.5 degrees, for
    // a pose that holds still and targets that change at the same moments.
    void advance(float deltaSeconds, const Pose& pose, const Mat4& placement = {});

    // Turns the chest, the neck, the head and the eyes. The weights are what the
    // lids and the eyes do, for a face that has morph targets for it.
    FaceWeights applyTo(Pose& pose) const;

    // How far the blink has closed the eyes, from 0 to 1.
    float getBlink() const;

private:
    struct AngleSpring
    {
        void step(const LookAngles& target, float smoothTime, float seconds);
        LookAngles get() const;

        CriticalSpring left;
        CriticalSpring up;
    };

    struct Eye
    {
        int node = -1;
        // In the space of the body.
        Quat rest;
        // From the head joint, while the model stands in rest.
        Vec3 offset {};
    };

    // How the pose holds the body before the gaze turns it.
    struct Facing
    {
        Quat chest;
        // Of the head, from the chest.
        LookAngles head {};
    };

    struct Head
    {
        Quat turn;
        Array<Vec3, 2> eyes;
    };

    using EyeAngles = Array<LookAngles, 2>;
    using Focus = std::optional<Vec3>;

    // What is left to go when the eyes set off.
    struct Saccade
    {
        EyeAngles offsets;
        double start = 0.0;
        double seconds = 0.0;
    };

    bool canPose(const Pose& pose) const;
    Quat turnOf(const PoseShaper& shaper, BodyJoint joint) const;
    Facing facingOf(const PoseShaper& shaper) const;
    Head headOf(const PoseShaper& shaper, const Facing& facing) const;
    Head turnBody(PoseShaper& shaper, const Facing& facing) const;

    LookAngles glanceAt(double seconds) const;
    LookAngles fixationShift() const;
    EyeAngles anglesToward(const Focus& focus,
                           const Head& head,
                           const Facing& facing) const;
    EyeAngles eyeAngles(const Head& head, const Facing& facing) const;
    LookAngles headGoal(const Head& head, const Facing& facing, double at) const;

    void noticeShift(float deltaSeconds, const Pose& pose, const Mat4& toModel);
    void startSaccade(const EyeAngles& offsets);
    void turnHeadToward(const LookAngles& goal, float seconds);

    void blink(double at);
    bool isBlinkingAt(double at) const;
    void blinkWithShift(float angle);
    FaceWeights faceFor(const EyeAngles& looks) const;

    const Model* model = nullptr;
    LivingGazeSettings settings;
    BodyRig rig;
    Array<Eye, 2> eyes;

    SmoothNoise glances;
    SmoothNoise glanceHeights;
    SmoothNoise fixations;
    SmoothNoise fixationHeights;
    SmoothNoise blinkTimes;
    SmoothNoise doubleBlinks;
    SmoothNoise shiftBlinks;

    float amount = 1.f;
    double time = 0.0;

    Focus wantedTarget;
    Focus target;
    // The target in the model's space.
    Focus focus;

    Vector<Saccade> saccades;
    double lastShift = -1.0;
    double headSetsOff = 0.0;
    LookAngles headTarget {};
    AngleSpring headTurn;
    AngleSpring neckTurn;
    AngleSpring chestTurn;

    double blinkStart = 0.0;
    double nextBlink = 0.0;
    bool hasBlinked = false;
    bool isDoubleBlink = false;
    std::int64_t blinkCount = 0;
    std::int64_t shiftCount = 0;
};
} // namespace EACPModels
