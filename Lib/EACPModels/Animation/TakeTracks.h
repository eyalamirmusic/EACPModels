#pragma once

#include "TakeAnalysis.h"

#include <functional>

namespace EACPModels
{
// First and last sample, both inside.
struct SampleRun
{
    int first = 0;
    int last = 0;
};

// A take's joints at even steps from its start to its end.
struct TakeTracks
{
    int size() const { return bodies.size(); }
    float timeAt(int index) const { return static_cast<float>(index) * step; }
    int samplesIn(float seconds) const;

    // In the space of the take, on the ground.
    Vec3 worldPlace(int index, BodyJoint joint) const;
    // Over where the joint is at rest.
    float liftOf(int index, BodyJoint joint) const;
    float worldSpeed(int index, BodyJoint joint) const;
    // Metres a second, up.
    float climbOf(int index, BodyJoint joint) const;
    // Of the footing, in radians a second, to the left.
    float turnRateOf(int index) const;

    // The sample and its neighbours, to measure speeds between.
    SampleRun around(int index) const;
    float secondsIn(const SampleRun& run) const;

    float step = 1.f;
    BodyRig rig {};
    Vector<Footing> footings {};
    Vector<BodyPlaces> bodies {};
};

TakeTracks trackTake(const MotionTake& take);

// Runs of at least shortest samples that start where enters holds and go on while
// stays does.
Vector<SampleRun> findRuns(int count,
                           int shortest,
                           const std::function<bool(int)>& enters,
                           const std::function<bool(int first, int at)>& stays);

// Left out while the body is on the floor, where limbs swing without striking.
Vector<LimbStrike> findStrikes(const TakeTracks& tracks);
} // namespace EACPModels
