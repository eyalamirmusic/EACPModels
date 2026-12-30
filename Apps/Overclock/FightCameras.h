#pragma once

#include "FightClock.h"

#include <string_view>

namespace OverclockDemo
{
// What a camera shows at one moment, and how its lens is set.
struct CameraShot
{
    SceneCamera camera;
    std::string_view name;
    // Which shot of the loop this is, or -1: the picture cuts where it changes.
    int index = -1;
    float focusDistance = 4.f;
    // 0 keeps everything sharp.
    float fNumber = 0.f;
};

// The loop's camera work, a pure function of its time: moving shots that cut
// hard from one to the next. The last runs on over the seam, so the loop closes
// in the middle of a move.
class FightCameras
{
public:
    static CameraShot at(double seconds);
    static int shotAt(double seconds);
    static double secondsAt(int shot);
    static int shotCount();
};
} // namespace OverclockDemo
