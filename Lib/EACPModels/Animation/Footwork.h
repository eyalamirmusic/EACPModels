#pragma once

#include "../Common.h"

#include <functional>

namespace EACPModels
{
// Somewhere on the ground, and which way it faces: radians about y, 0 for +z.
struct Footing
{
    Vec3 position {};
    float heading = 0.f;

    Vec3 toWorld(const Vec3& local) const;
    Vec3 toLocal(const Vec3& world) const;
};

// Where the way between two footings leads when it sets out from start instead,
// its distance scaled. A take placed at start is, at any time, on
// travelledFrom(start, its first footing, its footing then); the next take
// starts from its last.
Footing travelledFrom(const Footing& start,
                      const Footing& from,
                      const Footing& to,
                      float scale = 1.f);

struct FootStep
{
    double start = 0.0;
    double end = 0.0;
    float height = 0.07f;
    // The foot lands where it belongs this long after it touches down, so that
    // the body travels over it.
    double ahead = 0.12;
};

// Every other step of a walk belongs to the same foot; this makes one foot's.
Vector<FootStep> evenSteps(double from, double to, double period, double swing);

struct FootPlant
{
    Footing footing;
    // 0 while it stands, 1 at the top of a step.
    float swing = 0.f;
};

// Where a foot is under a body that follows a path. Between its steps it stands
// where the last one put it, whatever the body does, so it never slides. home is
// the foot's place in the path's space; steps are in order of time and
// do not overlap; before the first one it stands at home as of `since`.
FootPlant plantFootAt(const std::function<Footing(double)>& path,
                      const Vec3& home,
                      const Vector<FootStep>& steps,
                      double since,
                      double time);
} // namespace EACPModels
