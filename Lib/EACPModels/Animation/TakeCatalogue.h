#pragma once

#include "TakeAnalysis.h"

#include <string>
#include <string_view>

namespace EACPModels
{
// "left hand"
std::string_view nameOf(BodyLimb limb);

// A header, a line for each strike and each still, airborne or low moment in
// order of time, and the times each foot stands. Every line ends in a newline.
//
// Heights are over the ground, reaches ahead of the pelvis and sides to its left,
// in metres, all to the wrist or the ankle.
std::string describeTake(std::string_view name, const TakeAnalysis& analysis);
} // namespace EACPModels
