#pragma once

#include "HumanView.h"

namespace HumanDemo
{
// Goes through the loop once without drawing and prints where each cue finds the
// person, how far apart the loop's ends are, how far the planted feet slide and
// when a knee turns suddenly.
void reportMovement(HumanView& view);
} // namespace HumanDemo
