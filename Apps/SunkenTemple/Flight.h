#pragma once

#include "LoopSpline.h"

#include <EACPModels/Scene/SceneCamera.h>

namespace SunkenTempleDemo
{
// The camera's flight round the temple, a closed curve through the keys in
// Flight.cpp, at a time of the loop.
SceneCamera flightCameraAt(float seconds);

// What the flight looks at then, which its lens focuses on when nothing
// solid stands nearer.
Vec3 flightTargetAt(float seconds);

// How long before then the flight came up through water at `level`; negative
// under it, or where it was dry for the last few seconds.
float secondsSinceSurfacing(float seconds, float level);

// A full-frame lens of this many millimetres, as a vertical field of view.
float verticalFovForLens(float focalMillimetres);
} // namespace SunkenTempleDemo
