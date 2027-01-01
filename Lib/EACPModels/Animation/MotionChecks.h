#pragma once

#include "BodyPose.h"

#include <numbers>
#include <optional>

namespace EACPModels
{
// Where a leg's joints are in the world, of any skeleton, in metres with y up.
struct LegPlaces
{
    Vec3 hip {};
    Vec3 knee {};
    Vec3 ankle {};
    Vec3 ball {};
};

// Of a model's left leg, 0, or its right one, 1, by where its nodes are in the
// world. None where the rig lacks a joint of the leg.
std::optional<LegPlaces>
    legPlaces(const BodyRig& rig, Span<const Mat4> nodeWorlds, int leg);

struct LegMotionLimits
{
    // How far along the ground the ball of a planted foot may get from where it
    // landed, in metres.
    float slide = 0.01f;

    // How sharply the speed of a knee's bend may change, in radians a second
    // squared. A walking knee bends at up to about 400 degrees a second, and that
    // changes by less than about 12000 degrees a second squared.
    float kneeAcceleration = 15000.f * std::numbers::pi_v<float> / 180.f;

    // A knee is measured at most this often, in seconds, so that a sudden turn
    // looks as sharp in short steps. Longer steps hide some of it.
    float kneeInterval = 1.f / 60.f;
};

// A foot that moved along the ground while it was planted.
struct FootSlide
{
    float getLength() const { return leftAt - landedAt; }

    int leg = 0;
    float landedAt = 0.f;
    // The first step that no longer has it planted.
    float leftAt = 0.f;
    // The furthest it got from where it landed, in metres.
    float distance = 0.f;
};

// A knee whose bend changes speed too suddenly.
struct KneeJerk
{
    int leg = 0;
    float time = 0.f;
    // In radians, 0 for a straight leg, and in radians a second.
    float bend = 0.f;
    float speedBefore = 0.f;
    float speedAfter = 0.f;
};

struct LegFindings
{
    bool isEmpty() const { return !slide && !jerk; }

    std::optional<FootSlide> slide {};
    std::optional<KneeJerk> jerk {};
};

// Watches one leg of any animation, a step at a time, for a planted foot that
// slides and a knee that jerks.
class LegMotionCheck
{
public:
    LegMotionCheck() = default;

    // The findings carry the leg's number.
    explicit LegMotionCheck(int legToWatch, const LegMotionLimits& limitsToUse = {});

    // What this step brings to light: a slide is told once the foot leaves the
    // ground. The time is only what the findings tell; deltaSeconds is how long
    // after the last step this one is, and the first step's is not used.
    LegFindings watch(const LegPlaces& places,
                      bool isPlanted,
                      float time,
                      float deltaSeconds);

    // At the end of the motion: the slide of a foot that is still planted. What
    // is watched next is another motion.
    std::optional<FootSlide> finish();

private:
    std::optional<FootSlide> watchFoot(const Vec3& ball, bool isPlanted, float time);
    std::optional<KneeJerk>
        watchKnee(const LegPlaces& places, float time, float deltaSeconds);
    std::optional<FootSlide> slideUntil(float time) const;

    struct Foot
    {
        bool isPlanted = false;
        Vec3 landedPlace {};
        float landedAt = 0.f;
        float lastTime = 0.f;
        float distance = 0.f;
    };

    struct Knee
    {
        int measured = 0;
        float sinceMeasured = 0.f;
        float bend = 0.f;
        float speed = 0.f;
        // The time that the speed was measured over.
        float interval = 0.f;
    };

    int leg = 0;
    LegMotionLimits limits;
    Foot foot;
    Knee knee;
};
} // namespace EACPModels
