#pragma once

#include "PerformanceAnalysis.h"

#include <functional>

namespace EACPModels
{
// How high the ground is over or under a place in the world.
using GroundHeight = std::function<float(const Vec3&)>;

float levelGround(const Vec3& place);

// A stretch for which the ball of a foot does not move.
struct FootHold
{
    // Seconds of the performance. In a loop it may reach over either end.
    TimeSpan time {};
    // Of the ball of the foot, in the world, as it stands on the ground there.
    Vec3 place {};
    float heading = 0.f;
    // Of the ground: up where it is level, or drops as at a kerb.
    Vec3 normal {0.f, 1.f, 0.f};
    // One quick low step leads here from the hold before.
    bool isSteppedTo = false;
    // From where the take has the ball as it lands and as it leaves, on ground of
    // the same height.
    Vec3 offAsItLands {};
    Vec3 offAsItLeaves {};
};

struct HeldMoment
{
    BodyMoment moment {};
    // What the pelvis gave way for the feet to reach, in the world.
    Vec3 pelvisShift {};
    // How far the balls of the left and the right foot are from their holds.
    Array<float, 2> shortBy {};
};

// A performance whose planted feet stand still on the ground. A foot is held
// where its phrase has it as it lands, or once the phrase has faded in; it eases
// onto the hold as it lands and off it as it leaves. Its heel rises as in the
// take, and a turn beyond a small one pivots it on its ball. Where a phrase takes
// over that stands elsewhere, or the take's own foot slides away from its hold,
// one quick step leads to the next, one foot after the other. The body rises and
// sinks with the ground under the feet, and no foot goes under it.
class HeldFeet
{
public:
    // Samples the whole performance: keep it. Keeps the performance, which must
    // outlive it.
    HeldFeet(const Performance& performanceToHold,
             const PerformanceAnalysis& analysis,
             GroundHeight groundToStandOn = levelGround);

    HeldMoment at(float time) const;

    // In order of time.
    const Vector<FootHold>& holdsOf(BodyLimb foot) const;

    const Performance& getPerformance() const { return *performance; }
    float groundAt(const Vec3& place) const { return ground(place); }

private:
    const Performance* performance = nullptr;
    GroundHeight ground = levelGround;
    Array<Vector<FootHold>, 2> holds;
};
} // namespace EACPModels
