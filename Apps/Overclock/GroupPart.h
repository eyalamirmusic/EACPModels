#pragma once

#include "FightBasics.h"

namespace OverclockDemo
{
struct Hold
{
    double from = 0.0;
    double to = 0.0;
};

// Turned to something other than Vesper for a while.
struct Glance
{
    double from = 0.0;
    double to = 0.0;
    Vec3 toward;
};

// One fighter's part in the fight of all against one.
struct GroupPart
{
    // Above the ground by y.
    MotionTrack<Vec3> place {};
    // Vesper's; a Warden looks where they go and then at her, except where they
    // are committed to a move.
    MotionTrack<float> heading {};
    double facesHerFrom = 50.0;
    Vector<Hold> commits {};
    Vector<Glance> glances {};
    Vector<float> headings {};

    MotionTrack<float> pitch {};
    MotionTrack<float> stride {};
    MotionTrack<Stance> stances {};
    Vector<Flight> flights {};
    std::array<Vector<FootStep>, 2> steps {};

    MotionTrack<Vec3> batonAlong {};
    MotionTrack<float> batonHeld {};
};
} // namespace OverclockDemo
