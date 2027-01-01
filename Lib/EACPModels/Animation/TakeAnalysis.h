#pragma once

#include "MotionTake.h"

namespace EACPModels
{
struct TimeSpan
{
    float getLength() const { return end - start; }
    bool contains(float time) const { return time >= start && time <= end; }

    // In seconds from the start of the take.
    float start = 0.f;
    float end = 0.f;
};

enum class BodyLimb
{
    LeftHand,
    RightHand,
    LeftFoot,
    RightFoot
};

const Array<BodyLimb, 4>& bodyLimbs();
bool isHand(BodyLimb limb);
BodyLimb mirrored(BodyLimb limb);

// The wrist or the ankle.
BodyJoint endJointOf(BodyLimb limb);

enum class StrikeKind
{
    Strike,
    // An arm that moves slower than a punch, as a block does.
    Sweep
};

enum class StrikePath
{
    // Away from the shoulder or the hip.
    Straight,
    // Across the body, as a hook, or with the hips turning into it, as a
    // roundhouse kick.
    Round,
    // As an uppercut.
    Rising,
    Falling
};

// A limb that is thrown out and comes back. The end of the limb is the wrist or
// the ankle: knuckles are some 8 cm further, the ball of a foot some 13 cm. Speeds
// are those on top of the body's own way over the ground and its turning.
struct LimbStrike
{
    BodyLimb limb = BodyLimb::LeftHand;
    StrikeKind kind = StrikeKind::Strike;
    StrikePath path = StrikePath::Straight;

    // From near rest, through the fastest moment and the furthest one, to back.
    float start = 0.f;
    float peak = 0.f;
    float contact = 0.f;
    float end = 0.f;

    // Where the end of the limb is at contact, in the space of the footing then:
    // take.footingAt(contact).toWorld(place) is where it hits in the take.
    Vec3 place {};
    // Which way it moves at its fastest, of length 1, and how fast: in the space
    // of the footing, in metres a second.
    Vec3 direction {};
    float speed = 0.f;
    // At contact: 1 for a straight limb.
    float extension = 0.f;
};

struct PlantedFoot
{
    BodyLimb foot = BodyLimb::LeftFoot;
    TimeSpan time {};
    // The ball of the foot's, in the take's space.
    Vec3 place {};
};

// The body stands and hardly moves: a place to cut to or from.
struct StillMoment
{
    TimeSpan time {};
    // The up of the line from the pelvis to the neck: 1 upright, 0 level.
    float upright = 1.f;
    // Between the balls of the feet, along the ground.
    float stanceWidth = 0.f;
};

enum class GroundlessKind
{
    // Both feet are lifted and the pelvis rises or falls.
    Airborne,
    // The pelvis is near the ground.
    Low
};

struct GroundlessMoment
{
    GroundlessKind kind = GroundlessKind::Airborne;
    TimeSpan time {};
    float lowestPelvis = 0.f;
    float highestPelvis = 0.f;
};

// What happens in a take, each list in order of time.
struct TakeAnalysis
{
    float duration = 0.f;
    // Along the path of the footing, and from its first straight to its last.
    float distanceTravelled = 0.f;
    float distanceMoved = 0.f;
    float lowestPelvis = 0.f;
    float highestPelvis = 0.f;

    Vector<LimbStrike> strikes {};
    Vector<PlantedFoot> planted {};
    Vector<StillMoment> still {};
    Vector<GroundlessMoment> groundless {};
};

// Samples the whole take, some thousand poses for a long one: keep the result.
TakeAnalysis analyseTake(const MotionTake& take);

// The analysis of the take as TakeSide::Mirrored plays it.
TakeAnalysis mirrored(const TakeAnalysis& analysis);
} // namespace EACPModels
