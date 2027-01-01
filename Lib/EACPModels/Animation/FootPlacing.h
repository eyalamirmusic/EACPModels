#pragma once

#include "BodyFit.h"

namespace EACPModels
{
// All in the space of the footing, unscaled, as BodyFit::placeOf has it.
struct FootGoal
{
    BodyLimb foot = BodyLimb::LeftFoot;
    // On the foot or its toes.
    BodyPoint point {};
    Vec3 place {};
    // At 0 the leg may be as straight as the body has it. At 1 it keeps a bend,
    // which draws the pelvis toward the foot.
    float firmness = 0.f;
};

struct PlacedFeet
{
    BodyPose body {};
    Vec3 pelvisShift {};
    // How far each point is from its place.
    Array<float, 2> shortBy {};
};

// Brings both feet to their places, turned as they are in the body. The pelvis
// gives way no further than the furthest shift.
PlacedFeet placeFeet(const BodyFit& fit,
                     const BodyPose& body,
                     const Array<FootGoal, 2>& goals,
                     float furthestShift);
} // namespace EACPModels
