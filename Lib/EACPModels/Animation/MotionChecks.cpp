#include "MotionChecks.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels
{
namespace
{
// The first speeds come from a pose that may still be settling.
constexpr auto kneeMeasuresToSettle = 3;

// Steps that add up to the interval may fall short of it by rounding.
constexpr auto wholeKneeInterval = 0.999f;

float kneeBendOf(const LegPlaces& places)
{
    auto thigh = normalize(places.knee - places.hip);
    auto shin = normalize(places.ankle - places.knee);
    return std::acos(std::clamp(dot(thigh, shin), -1.f, 1.f));
}
} // namespace

std::optional<LegPlaces>
    legPlaces(const BodyRig& rig, Span<const Mat4> nodeWorlds, int leg)
{
    auto isLeft = leg == 0;
    auto hip = isLeft ? BodyJoint::LeftThigh : BodyJoint::RightThigh;
    auto knee = isLeft ? BodyJoint::LeftCalf : BodyJoint::RightCalf;
    auto ankle = isLeft ? BodyJoint::LeftFoot : BodyJoint::RightFoot;
    auto ball = isLeft ? BodyJoint::LeftBall : BodyJoint::RightBall;

    if (!rig.has(hip) || !rig.has(knee) || !rig.has(ankle) || !rig.has(ball))
        return {};

    auto place = [&](BodyJoint joint)
    { return transformPoint(nodeWorlds[rig.nodeOf(joint)], {}); };

    return LegPlaces {.hip = place(hip),
                      .knee = place(knee),
                      .ankle = place(ankle),
                      .ball = place(ball)};
}

LegMotionCheck::LegMotionCheck(int legToWatch, const LegMotionLimits& limitsToUse)
    : leg(legToWatch)
    , limits(limitsToUse)
{
}

LegFindings LegMotionCheck::watch(const LegPlaces& places,
                                  bool isPlanted,
                                  float time,
                                  float deltaSeconds)
{
    return {.slide = watchFoot(places.ball, isPlanted, time),
            .jerk = watchKnee(places, time, deltaSeconds)};
}

std::optional<FootSlide> LegMotionCheck::finish()
{
    auto slide = foot.isPlanted ? slideUntil(foot.lastTime) : std::nullopt;
    foot = {};
    knee = {};
    return slide;
}

std::optional<FootSlide>
    LegMotionCheck::watchFoot(const Vec3& ball, bool isPlanted, float time)
{
    auto wasPlanted = std::exchange(foot.isPlanted, isPlanted);
    foot.lastTime = time;

    if (!isPlanted)
        return wasPlanted ? slideUntil(time) : std::nullopt;

    if (!wasPlanted)
    {
        foot.landedPlace = ball;
        foot.landedAt = time;
        foot.distance = 0.f;
    }

    auto moved = ball - foot.landedPlace;
    foot.distance = std::max(foot.distance, std::hypot(moved.x, moved.z));
    return {};
}

std::optional<FootSlide> LegMotionCheck::slideUntil(float time) const
{
    if (foot.distance <= limits.slide)
        return {};

    return FootSlide {.leg = leg,
                      .landedAt = foot.landedAt,
                      .leftAt = time,
                      .distance = foot.distance};
}

std::optional<KneeJerk> LegMotionCheck::watchKnee(const LegPlaces& places,
                                                  float time,
                                                  float deltaSeconds)
{
    if (knee.measured == 0)
    {
        knee.bend = kneeBendOf(places);
        knee.measured = 1;
        return {};
    }

    knee.sinceMeasured += deltaSeconds;

    if (knee.sinceMeasured <= 0.f
        || knee.sinceMeasured < limits.kneeInterval * wholeKneeInterval)
        return {};

    auto interval = knee.sinceMeasured;
    auto bend = kneeBendOf(places);
    auto speed = (bend - knee.bend) / interval;
    auto acceleration = (speed - knee.speed) / ((interval + knee.interval) * 0.5f);
    auto isJerk = knee.measured >= kneeMeasuresToSettle
                  && std::abs(acceleration) > limits.kneeAcceleration;
    auto speedBefore = knee.speed;

    knee = {.measured = knee.measured + 1,
            .sinceMeasured = 0.f,
            .bend = bend,
            .speed = speed,
            .interval = interval};

    if (!isJerk)
        return {};

    return KneeJerk {.leg = leg,
                     .time = time,
                     .bend = bend,
                     .speedBefore = speedBefore,
                     .speedAfter = speed};
}
} // namespace EACPModels
