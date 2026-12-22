#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>

#include <cmath>

using namespace nano;
using namespace EACPModels::Render;

auto tClockHolds = test("Sequence/heldTimeDoesNotPass") = []
{
    auto clock = FixedStepClock {60.0};
    check(clock.held().time == 0.0 && clock.held().delta == 0.0);

    auto moved = clock.advance();
    check(clock.held().time == moved.time);
    check(clock.held().delta == 0.0);
};

auto tClockSteps = test("Sequence/stepsAddUpExactly") = []
{
    constexpr auto framesInTour = 128 * 60;
    auto clock = FixedStepClock {60.0};
    auto summed = 0.0;
    auto last = clock.held();

    for (int frame = 0; frame < framesInTour; ++frame)
    {
        last = clock.advance();
        summed += last.delta;
        check(std::abs(last.delta - 1.0 / 60.0) < 1e-12);
    }

    check(last.time == 128.0);
    check(std::abs(summed - 128.0) < 1e-9);
};

auto tSequenceFrames = test("Sequence/framesCoverFromUpToTo") = []
{
    auto settings = SequenceSettings {};
    check(settings.frameCount() == 0, "no length yet");

    settings.to = 128.f;
    check(settings.frameCount() == 7680);

    settings.from = 126.5f;
    settings.framesPerSecond = 30.f;
    check(settings.frameCount() == 45);
    check(sequenceFrameName(1) == "frame_000001.png");
};
