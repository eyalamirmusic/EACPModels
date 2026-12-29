#pragma once

#include <EACPModels/EACPModels.h>

namespace OverclockDemo
{
using namespace EACPModels;

inline constexpr auto loopSeconds = 90.0;

double loopTime(double seconds);

// A wave of whole turns per loop, so that it meets itself at the seam.
float loopWave(double seconds, int turns, float phase = 0.f);

// How fast the action runs: slowed in the third quarter.
const TimeCurve& actionCurve();

// The circuit world's sphere at one moment of the loop.
struct CircuitWipe
{
    // As a share of the radius that covers all that is seen.
    float reach = 0.f;
    // The sphere holds the street, and the circuit world is around it.
    bool streetInside = false;
};

CircuitWipe circuitWipeAt(double seconds);
} // namespace OverclockDemo
