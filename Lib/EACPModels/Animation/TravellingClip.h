#pragma once

#include "HeldFeet.h"

#include <optional>

namespace EACPModels
{
// A clip on a character, with its planted feet held, from its start to its end or
// around a loop that keeps travelling. However far apart the ends of the loop are,
// each round sets out with the same heading, so a walk stays straight.
//
// Times are seconds of the clip up to the end of the first round, and go on from
// there. The pose at any time stands on the clip's own footing, which starts at {}.
class TravellingClip
{
public:
    // The loop is cut to the clip, and ignored if it is too short. Samples the
    // whole clip: keep it. Keeps the library and the fit, which must outlive it.
    TravellingClip(const Model& library,
                   int animationIndex,
                   const BodyFit& fitToUse,
                   std::optional<TimeSpan> loopToPlay = {});

    // The performance inside points to its take.
    TravellingClip(const TravellingClip&) = delete;
    TravellingClip& operator=(const TravellingClip&) = delete;

    int getAnimation() const { return animation; }
    float getDuration() const { return take.getDuration(); }
    const std::optional<TimeSpan>& getLoop() const { return loop; }

    BodyMoment at(float time) const { return held->at(time).moment; }
    Footing footingAt(float time) const { return performance.at(time).footing; }
    Vec3 velocityAt(float time) const;

    // Which way the character goes on from there. For a loop, the way a walk leads,
    // or the average way it faces if it stays in place or goes to the side.
    float courseAt(float time) const;

    // What holds the foot then, or null.
    const FootHold* holdAt(int foot, float time) const;

    struct Round
    {
        float time = 0.f;
        // What to add to the clip's place for the earlier time to go on from it.
        Vec3 travelled {};
    };

    // The same moment of an earlier round for a time past the last one laid out.
    Round wrapped(float time) const;

private:
    void layOut();
    Vec3 roundTravel() const;

    int animation = -1;
    MotionTake take;
    TakeAnalysis analysis;
    std::optional<TimeSpan> loop;
    Performance performance;
    // Set off once the performance is laid out.
    std::optional<HeldFeet> held;
    float wrapsAt = 0.f;
    float course = 0.f;
};
} // namespace EACPModels
