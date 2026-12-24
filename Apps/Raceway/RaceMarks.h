#pragma once

#include "RaceScene.h"

namespace RacewayDemo
{
// The rubber every tyre lays over the lap where it slips, for
// RenderOptions::surfaceMarks, in the race's seconds. What one lap lays has
// gone when the next lays it again, so the lap's seam does not show.
Blocks::SurfaceMarks layTyreMarks(const Race& race);
} // namespace RacewayDemo
