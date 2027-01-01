#pragma once

#include "HeldFeet.h"

namespace EACPModels
{
inline constexpr auto bothFeet =
    Array<BodyLimb, 2> {BodyLimb::LeftFoot, BodyLimb::RightFoot};

// The holds of the left and the right foot, each in order of time.
Array<Vector<FootHold>, 2> planFootHolds(const Performance& performance,
                                         const PerformanceAnalysis& analysis,
                                         const GroundHeight& ground);
} // namespace EACPModels
