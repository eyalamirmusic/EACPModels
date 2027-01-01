#pragma once

#include "HeldFeet.h"

namespace EACPModels
{
struct StrikeAim
{
    // Of the performance, as analysePerformance times it.
    LimbStrike strike {};
    // What hits, as BodyFit::knucklesOf or ballOf.
    BodyPoint point {};
    // Where it is to hit at contact, in the world.
    Vec3 target {};
    // The most that the strike is moved.
    float furthest = 0.25f;
};

// How much of its correction a strike has: none as it sets out, all of it at
// contact and none once it is back.
float aimWeightAt(const LimbStrike& strike, float time);

struct AimedMoment
{
    BodyMoment moment {};
    float weight = 0.f;
    // The target is further away than the strike may be moved.
    bool isCapped = false;
    // How far the point is from where the strike was moved to, in the world.
    float shortBy = 0.f;
};

// The held moment at that time, with a strike moved to hit its target. It keeps
// its own path otherwise. A punch that is short leans the trunk into it, a kick
// draws the hips along, while the other foot stays where it is.
AimedMoment aimedAt(const HeldFeet& performer,
                    const BodyMoment& held,
                    float time,
                    const StrikeAim& aim);

// The same for a body that other strikes have moved from the held one.
AimedMoment aimedAt(const HeldFeet& performer,
                    const BodyMoment& held,
                    const BodyPose& moved,
                    float time,
                    const StrikeAim& aim);
} // namespace EACPModels
