#pragma once

#include "Gaze.h"
#include "StrikeAim.h"

namespace EACPModels
{
struct StagedMoment
{
    // For BodyFit::write.
    BodyMoment moment {};
    // What the pelvis gave way for the held feet, in the world.
    Vec3 pelvisShift {};
    // Of the aims, in their order: whether each is capped, how far short it is.
    Vector<AimedMoment> aimed {};
};

// A performer at a time, corrected for the scene they are in: feet that hold the
// ground, strikes that hit what they are aimed at, and a face that looks at a
// target, which here is in the world. While a strike is on its way the chest is
// left to it.
StagedMoment stagedAt(const HeldFeet& performer,
                      float time,
                      const Vector<StrikeAim>& aims = {},
                      const std::optional<Gaze>& gaze = {});
} // namespace EACPModels
