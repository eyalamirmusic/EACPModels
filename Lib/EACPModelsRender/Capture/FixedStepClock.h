#pragma once

#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// Frame times a fixed step apart whatever the wall clock does. Each time is
// worked out from the frame's index, so a long run gathers no rounding error.
class FixedStepClock
{
public:
    explicit FixedStepClock(double framesPerSecondToUse);

    // The current time once more, with no time passed.
    eacp::Threads::FrameTime held() const;

    // The next frame's time.
    eacp::Threads::FrameTime advance();

private:
    double secondsAt(int frameIndex) const;

    double framesPerSecond;
    int frame = 0;
};
} // namespace EACPModels::Render
