#pragma once

#include "BodyFit.h"

namespace EACPModels
{
struct LimbTarget
{
    BodyLimb limb = BodyLimb::LeftHand;
    // On the hand or the foot of the limb, as BodyFit::knucklesOf, or its toes; or
    // on its forearm or shin, which the hand or the foot then turns along with.
    BodyPoint point {};
    // In the space of the footing, unscaled, as BodyFit::placeOf has it.
    Vec3 place {};
    // 0 leaves the limb as it is, 1 brings the point all the way.
    float weight = 1.f;
    // Whether the hand or the foot turns along with the bone it is on, rather
    // than stay turned as it was.
    bool endFollows = false;
};

struct LimbReach
{
    BodyPose body {};
    // How far the point is from where it was to go.
    float shortBy = 0.f;
};

// Bends an elbow or a knee, and swings the limb about its shoulder or hip, to
// bring a point at its end to a place. The joint bends the way it already did,
// never backwards, and stops just short of straight.
LimbReach
    reachedWith(const BodyFit& fit, const BodyPose& body, const LimbTarget& target);

// The most of a limb's length that a reach stretches it to.
inline constexpr auto straightestReach = 0.9985f;
} // namespace EACPModels
