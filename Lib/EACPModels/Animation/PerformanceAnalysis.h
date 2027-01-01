#pragma once

#include "Performance.h"

namespace EACPModels
{
struct PerformedStrike
{
    int phrase = 0;
    // Timed in the performance, its speed as fast as the phrase is paced.
    LimbStrike strike {};
    // Where the character's wrist or ankle is at contact, in the world.
    Vec3 place {};
};

// What the leading phrases do, all in seconds of the performance and in order of
// time. A strike belongs to the phrase that leads at its contact.
//
// In a loop, contacts and the starts of spans are within its length. A span
// across the seam is split there; a strike may start before 0 or end after the
// length.
struct PerformanceAnalysis
{
    Vector<PerformedStrike> strikes {};
    // Each place is that of the ball of the character's foot, in the world. A
    // foot that stands when its phrase runs out stands while the pose is held.
    Vector<PlantedFoot> planted {};
    Vector<StillMoment> still {};
};

PerformanceAnalysis analysePerformance(const Performance& performance);
} // namespace EACPModels
