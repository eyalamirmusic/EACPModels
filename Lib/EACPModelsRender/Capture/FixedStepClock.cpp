#include "FixedStepClock.h"

namespace EACPModels::Render
{
FixedStepClock::FixedStepClock(double framesPerSecondToUse)
    : framesPerSecond(framesPerSecondToUse)
{
}

double FixedStepClock::secondsAt(int frameIndex) const
{
    return frameIndex / framesPerSecond;
}

eacp::Threads::FrameTime FixedStepClock::held() const
{
    return {.time = secondsAt(frame), .delta = 0.0};
}

eacp::Threads::FrameTime FixedStepClock::advance()
{
    auto before = secondsAt(frame);
    auto now = secondsAt(++frame);
    return {.time = now, .delta = now - before};
}
} // namespace EACPModels::Render
