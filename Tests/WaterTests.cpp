#include <EACPModelsBlocks/Water/RippleMaths.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <limits>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;

namespace WaterTests
{
namespace
{
bool nearInDouble(double a, double b, double allowed)
{
    return std::abs(a - b) <= allowed;
}

int stepsOver(double seconds, int frames, double stepSeconds)
{
    auto clock = RippleClock {};
    auto steps = 0;

    for (int i = 0; i < frames; ++i)
        steps +=
            clock.takeSteps(static_cast<float>(seconds / frames), stepSeconds, 1000);

    return steps;
}
} // namespace
} // namespace WaterTests

using namespace WaterTests;

auto tStableStep = test("Water/theStepStaysWithinTheCflLimit") = []
{
    for (auto speed: {0.f, 0.5f, 1.5f, 20.f, 1000.f})
        for (auto columns: {16, 256, 2048})
        {
            auto settings = RippleSettings {};
            settings.waveSpeed = speed;
            settings.columns = columns;
            auto cell = rippleCellSize(settings);
            auto courant =
                speed * rippleStepSeconds(settings)
                * std::sqrt(1.0 / (cell.x * cell.x) + 1.0 / (cell.y * cell.y));
            check(courant <= rippleStabilityMargin + 1e-6);
            check(rippleStepSeconds(settings) > 0.0);
        }

    auto gentle = RippleSettings {};
    check(nearInDouble(rippleStepSeconds(gentle), 1.0 / 120.0, 1e-9),
          "the defaults take the step asked for");
};

auto tQuality = test("Water/qualityPicksSquareCellsInWholeGroups") = []
{
    auto cellsAt = [](RippleQuality quality)
    {
        auto settings = makeRippleSettings({1.f, 2.f}, {8.f, 12.f}, quality);
        auto cell = rippleCellSize(settings);
        check(settings.columns % 8 == 0 && settings.rows % 8 == 0);
        check(nearInDouble(cell.x / cell.y, 1.0, 0.1), "nearly square");
        check(settings.origin == Vec2 {1.f, 2.f});
        return settings.columns * settings.rows;
    };

    auto low = cellsAt(RippleQuality::Low);
    auto medium = cellsAt(RippleQuality::Medium);
    auto high = cellsAt(RippleQuality::High);
    check(low < medium && medium < high);
    check(high == 256 * 384);
};

auto tSanitize = test("Water/settingsOutOfRangeAreBroughtIn") = []
{
    auto wild = RippleSettings {};
    wild.size = {0.f, std::numeric_limits<float>::quiet_NaN()};
    wild.columns = 0;
    wild.rows = 1 << 20;
    wild.damping = -1.f;
    wild.waveSpeed = std::numeric_limits<float>::infinity();
    wild.stepsPerSecond = 0.f;
    wild.maxStepsPerFrame = 0;

    auto settings = sanitizeRippleSettings(wild);
    check(settings.size.x > 0.f && settings.size.y > 0.f);
    check(settings.columns >= 8 && settings.rows <= 2048);
    check(settings.damping == 0.f && std::isfinite(settings.waveSpeed));
    check(rippleStepSeconds(settings) > 0.0 && settings.maxStepsPerFrame == 1);
    check(sanitizeRippleSettings(RippleSettings {}) == RippleSettings {});
};

auto tClock = test("Water/theSameTimeTakesTheSameStepsAtAnyFrameRate") = []
{
    auto step = 1.0 / 120.0;

    for (auto frames: {30, 48, 60, 90, 120, 144, 240, 1000})
        check(stepsOver(2.0, frames, step) == 240);

    auto clock = RippleClock {};
    check(clock.takeSteps(10.0, step, 8) == 8, "a long frame is capped");
    check(clock.takeSteps(step, step, 8) == 1, "and what it missed is dropped");
    check(clock.takeSteps(-1.0, step, 8) == 0);
    check(clock.takeSteps(std::numeric_limits<double>::quiet_NaN(), step, 8) == 0);
    check(clock.takeSteps(step * 0.25, step, 8) == 0);
    check(nearInDouble(clock.lagSeconds(step), step * 0.75, 1e-9));
};

auto tDisturbances = test("Water/disturbancesKeepTheWaterTheyMoveWhenWidened") = []
{
    auto settings = RippleSettings {};
    auto cell = rippleCellSize(settings);
    auto narrow = makeRippleDrop(settings, {0.f, 0.f}, 0.01f, 0.1f);
    check(narrow.has_value());
    check(nearInDouble(
        narrow->shape.x, std::max(cell.x, cell.y) * minRippleRadiusCells, 1e-6));
    check(nearInDouble(narrow->shape.y, 0.1 * 0.01 * 0.01 / 12.0, 1e-9));

    auto nan = std::numeric_limits<float>::quiet_NaN();
    check(!makeRippleDrop(settings, {nan, 0.f}, 0.2f, 0.1f).has_value());
    check(!makeRippleDrop(settings, {0.f, 0.f}, 0.f, 0.1f).has_value());
    check(!makeRippleDrop(settings, {0.f, 0.f}, 0.2f, nan).has_value());

    auto still = Vec2 {1.f, 1.f};
    check(!makeRippleStroke(settings, still, still, 0.2f, 0.1f).has_value(),
          "a pointer that did not move");

    auto stroke = makeRippleStroke(settings, {0.f, 0.f}, {3.f, 4.f}, 0.2f, 0.1f);
    check(stroke.has_value() && nearInDouble(stroke->shape.z, 5.0, 1e-6));
    check(nearInDouble(stroke->path.z, 0.6, 1e-6)
          && nearInDouble(stroke->path.w, 0.8, 1e-6));
};
