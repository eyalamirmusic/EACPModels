#include <EACPModelsBlocks/Quality/QualityGovernor.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;

namespace
{
using FrameTimes = QualityGovernor::FrameTimes;
using Limit = QualityGovernor::Limit;

constexpr auto refresh60 = 1000.0 / 60.0;
constexpr auto refresh120 = 1000.0 / 120.0;

QualityGovernor makeGovernor(int startLevel = 3)
{
    auto settings = QualityGovernor::Settings {};
    settings.numLevels = 4;
    settings.startLevel = startLevel;
    return QualityGovernor {settings};
}

// A display that shows a frame at its next refresh, and a GPU and a CPU that
// take a time each at each level.
struct MadeUpDevice
{
    FrameTimes frameAt(int level) const
    {
        auto gpu = gpuAt(level);
        auto busiest = std::max({cpu, gpu, 0.1});
        auto interval = std::ceil(busiest / refresh - 0.001) * refresh;
        return {.interval = interval, .cpu = cpu, .gpu = reported(gpu)};
    }

    double refresh = refresh60;
    double cpu = 2.0;
    std::function<double(int)> gpuAt = [](int) { return 4.0; };
    std::function<double(double)> reported = [](double gpu) { return gpu; };
};

double notReported(double)
{
    return 0.0;
}

// A display whose frames, at each level, regularly miss a share of its
// refreshes, seen through a timer that is up to a millisecond off.
struct MissingDevice
{
    FrameTimes frameAt(int level)
    {
        owed += missedAt(level);
        auto misses = owed >= 1.0;

        if (misses)
            owed -= 1.0;

        auto lastError = std::sin(frames * 2.4);
        auto error = std::sin(++frames * 2.4);

        return {.interval = refresh * (misses ? 2.0 : 1.0) + error - lastError,
                .cpu = cpu,
                .gpu = reported(gpuAt(level))};
    }

    double refresh = refresh60;
    double cpu = 2.0;
    std::function<double(int)> gpuAt = [](int) { return 15.0; };
    std::function<double(int)> missedAt = [](int) { return 0.11; };
    std::function<double(double)> reported = [](double gpu) { return gpu; };
    double owed = 0.0;
    int frames = 0;
};

// Returns how many times the level changed.
template <typename Device>
int run(QualityGovernor& governor, Device& device, double seconds)
{
    auto changes = 0;

    for (auto passed = 0.0; passed < seconds * 1000.0;)
    {
        auto frame = device.frameAt(governor.getLevel());
        passed += frame.interval;

        if (governor.addFrame(frame))
            ++changes;
    }

    return changes;
}
} // namespace

auto tPacedSteady = test("QualityGovernor/steadyAtTheRefreshStaysAtTheTop") = []
{
    for (auto refresh: {1000.0 / 50.0, refresh60, refresh120, 1000.0 / 144.0})
    {
        auto governor = makeGovernor();
        auto device = MadeUpDevice {.refresh = refresh, .reported = notReported};

        check(run(governor, device, 60.0) == 0);
        check(governor.getLimit() == Limit::None);
        check(std::abs(governor.getRefreshMilliseconds() - refresh) < 0.01);
        check(governor.getTargetMilliseconds() >= refresh60 - 0.01);
    }
};

auto tPacedGpu = test("QualityGovernor/aBusyGpuDropsUntilFramesComeInTime") = []
{
    for (const auto& reported: {std::function<double(double)> {notReported},
                                std::function<double(double)> {
                                    [](double gpu) { return std::round(gpu); }}})
    {
        auto governor = makeGovernor();
        auto device = MadeUpDevice {.reported = reported};
        device.gpuAt = [](int level) { return level >= 2 ? 25.0 : 15.0; };

        check(run(governor, device, 20.0) == 2);
        check(governor.getLevel() == 1);
        check(governor.getLimit() == Limit::None);
    }
};

auto tPacedFloor = test("QualityGovernor/aHopelessGpuEndsAtTheLowest") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {};
    device.gpuAt = [](int) { return 90.0; };

    run(governor, device, 60.0);
    check(governor.getLevel() == 0);
    check(governor.getLimit() == Limit::Gpu);
};

auto tPacedCpu = test("QualityGovernor/aBusyCpuKeepsTheQuality") = []
{
    for (auto gpuTime: {0.0, 4.0})
    {
        auto governor = makeGovernor();
        auto device = MadeUpDevice {.cpu = 28.0};
        device.reported = [gpuTime](double) { return gpuTime; };

        check(run(governor, device, 60.0) == 0);
        check(governor.getLimit() == Limit::Cpu);
    }
};

auto tPacedUnexplained = test("QualityGovernor/dropsThatDoNotHelpAreTakenBack") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {.refresh = 1000.0 / 30.0, .reported = notReported};

    run(governor, device, 20.0);
    check(governor.getLevel() == 3);
    check(run(governor, device, 15.0) == 0, "and left alone for a while");
};

auto tPacedTrying = test("QualityGovernor/saysWhileADropMayBeTakenBack") = []
{
    auto unexplained = MadeUpDevice {.reported = notReported};
    unexplained.gpuAt = [](int) { return 30.0; };
    auto governor = makeGovernor();

    while (governor.getLevel() == 3)
        governor.addFrame(unexplained.frameAt(3));

    check(governor.isTryingDrops());
    run(governor, unexplained, 15.0);
    check(governor.getLevel() == 3 && !governor.isTryingDrops());

    auto explained = MadeUpDevice {};
    explained.gpuAt = [](int) { return 30.0; };
    governor = makeGovernor();
    run(governor, explained, 30.0);
    check(governor.getLevel() == 0 && !governor.isTryingDrops());
};

auto tPacedTryingOther =
    test("QualityGovernor/dropsWithAnotherCauseFoundAreTakenBack") = []
{
    auto unsteady = [](int frame, double cpu, double gpu)
    {
        return FrameTimes {
            .interval = frame % 2 == 0 ? 27.0 : 39.0, .cpu = cpu, .gpu = gpu};
    };

    struct Cause
    {
        double cpu = 0.0;
        double gpu = 0.0;
        Limit limit = Limit::None;
    };

    for (const auto& cause:
         {Cause {28.0, 10.0, Limit::Cpu}, Cause {2.0, 3.0, Limit::Display}})
    {
        auto governor = makeGovernor();
        auto frames = 0;

        while (governor.getLevel() == 3 && frames < 3000)
            governor.addFrame(unsteady(++frames, 2.0, 10.0));

        check(governor.isTryingDrops());

        for (int frame = 0; frame < 100; ++frame)
            governor.addFrame(unsteady(frame, cause.cpu, cause.gpu));

        check(governor.getLimit() == cause.limit);
        check(governor.getLevel() == 3 && !governor.isTryingDrops());

        for (int frame = 0; frame < 600; ++frame)
            check(!governor.addFrame(unsteady(frame, 2.0, 10.0)));
    }
};

auto tPacedRestart = test("QualityGovernor/framesBeforeARestartAreForgotten") = []
{
    auto governor = makeGovernor();
    auto fast = MadeUpDevice {.reported = notReported};
    run(governor, fast, 5.0);

    for (int late = 0; late < 40; ++late)
    {
        governor.restartTiming();

        for (int frame = 0; frame < 25; ++frame)
            check(!governor.addFrame(FrameTimes {.interval = 50.0, .cpu = 2.0}));
    }

    check(governor.getLevel() == 3);
};

auto tPacedHeadroom = test("QualityGovernor/gpuTimeShowsRoomToClimb") = []
{
    auto governor = makeGovernor(0);
    auto device = MadeUpDevice {};

    run(governor, device, 40.0);
    check(governor.getLevel() == 3);

    auto fast = makeGovernor(0);
    device.refresh = refresh120;
    device.reported = notReported;
    run(fast, device, 40.0);
    check(fast.getLevel() == 3, "so does a display faster than the target");
};

auto tPacedDisplay = test("QualityGovernor/aSlowDisplayWithAnIdleGpuIsInTime") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {.refresh = 1000.0 / 30.0};

    check(run(governor, device, 60.0) == 0);
    check(governor.getLimit() == Limit::Display);

    auto low = makeGovernor(0);
    run(low, device, 60.0);
    check(low.getLevel() == 3);

    for (int frame = 0; frame < 1000; ++frame)
        check(!governor.addFrame(FrameTimes {
            .interval = frame % 3 == 0 ? 16.0 : 34.0, .cpu = 1.0, .gpu = 3.0}));
};

auto tPacedTrial = test("QualityGovernor/withoutGpuTimesItClimbsOnTrial") = []
{
    auto governor = makeGovernor(0);
    auto device = MadeUpDevice {.reported = notReported};

    check(run(governor, device, 25.0) == 0, "not before a long steady time");
    check(run(governor, device, 15.0) == 1);
    check(governor.getLevel() == 1);
};

auto tPacedBorderline = test("QualityGovernor/aBorderlineLoadDoesNotOscillate") = []
{
    for (const auto& reported:
         {std::function<double(double)> {notReported},
          std::function<double(double)> {[](double gpu) { return gpu; }}})
    {
        auto governor = makeGovernor();
        auto device = MadeUpDevice {.reported = reported};
        device.gpuAt = [](int level) { return level == 3 ? 17.5 : 11.0; };

        check(run(governor, device, 20.0) == 1);
        check(governor.getLevel() == 2);

        auto firstTenMinutes = run(governor, device, 600.0);
        auto nextTenMinutes = run(governor, device, 600.0);
        check(firstTenMinutes <= 8 && firstTenMinutes % 2 == 0);
        check(nextTenMinutes <= 2, "each failed trial doubles the wait");
        check(governor.getLevel() == 2);
    }
};

auto tPacedTrialEnds = test("QualityGovernor/aFailedTrialEndsAtOnce") = []
{
    auto governor = makeGovernor(2);
    auto device = MadeUpDevice {.reported = notReported};
    device.gpuAt = [](int level) { return level == 3 ? 20.0 : 12.0; };

    auto passed = 0.0;
    auto atTheTop = 0.0;

    while (passed < 60000.0)
    {
        auto frame = device.frameAt(governor.getLevel());
        passed += frame.interval;

        if (governor.getLevel() == 3)
            atTheTop += frame.interval;

        governor.addFrame(frame);
    }

    check(atTheTop > 0.0 && atTheTop < 1200.0);
    check(governor.getLevel() == 2);
};

auto tPacedMissed = test("QualityGovernor/regularlyMissedRefreshesDrop") = []
{
    for (auto refresh: {refresh60, 1000.0 / 50.0})
    {
        for (const auto& reported:
             {std::function<double(double)> {notReported},
              std::function<double(double)> {[](double gpu) { return gpu; }}})
        {
            auto governor = makeGovernor();
            auto device = MissingDevice {.refresh = refresh, .reported = reported};
            device.gpuAt = [](int level) { return level == 3 ? 15.0 : 11.0; };
            device.missedAt = [](int level) { return level == 3 ? 0.11 : 0.0; };

            check(run(governor, device, 10.0) == 1);
            check(governor.getLevel() == 2);
            check(governor.getLimit() == Limit::None);
        }
    }
};

auto tPacedFastMissed = test("QualityGovernor/aFastDisplayIsHeldToTheTarget") = []
{
    for (auto refresh: {refresh120, 1000.0 / 144.0})
    {
        auto governor = makeGovernor();
        auto device = MissingDevice {.refresh = refresh};
        device.missedAt = [](int) { return 0.5; };

        check(run(governor, device, 60.0) == 0, "half its refreshes are enough");
        check(governor.getLimit() == Limit::None);
    }
};

auto tPacedRareMiss = test("QualityGovernor/aRefreshMissedNowAndThenIsInTime") = []
{
    for (const auto& reported:
         {std::function<double(double)> {notReported},
          std::function<double(double)> {[](double gpu) { return gpu; }}})
    {
        auto governor = makeGovernor();
        auto device = MissingDevice {.reported = reported};
        device.missedAt = [](int) { return 0.01; };

        check(run(governor, device, 120.0) == 0);
        check(governor.getLimit() == Limit::None);
    }
};

auto tPacedCpuMissed = test("QualityGovernor/refreshesTheCpuMissesDropNothing") = []
{
    for (auto gpuTime: {0.0, 4.0})
    {
        for (auto missed: {0.11, 0.18})
        {
            auto governor = makeGovernor();
            auto device = MissingDevice {.cpu = 15.0};
            device.missedAt = [missed](int) { return missed; };
            device.reported = [gpuTime](double) { return gpuTime; };

            check(run(governor, device, 120.0) == 0);
            check(governor.getLimit() == Limit::Cpu);
        }
    }
};

auto tPacedMissedBounce = test("QualityGovernor/missedRefreshesDoNotOscillate") = []
{
    for (const auto& reported:
         {std::function<double(double)> {notReported},
          std::function<double(double)> {[](double gpu) { return gpu; }}})
    {
        auto governor = makeGovernor();
        auto device = MissingDevice {.reported = reported};
        device.gpuAt = [](int level) { return level == 3 ? 15.0 : 11.5; };
        device.missedAt = [](int level) { return level == 3 ? 0.11 : 0.0; };

        check(run(governor, device, 20.0) == 1);
        check(governor.getLevel() == 2);
        check(run(governor, device, 600.0) <= 8);
        check(run(governor, device, 600.0) <= 2);
        check(governor.getLevel() == 2);
    }
};

auto tPacedOneWay = test("QualityGovernor/oneLoadMovesTheLevelOneWay") = []
{
    for (auto gpu = 8.0; gpu <= 16.0; gpu += 0.25)
    {
        for (auto missed: {0.0, 0.03, 0.05, 0.06, 0.07, 0.1, 0.15})
        {
            auto startLevel = 2;
            auto governor = makeGovernor(startLevel);
            auto device = MissingDevice {};
            device.gpuAt = [gpu](int) { return gpu; };
            device.missedAt = [missed](int) { return missed; };

            auto changes = run(governor, device, 300.0);
            check(changes == std::abs(governor.getLevel() - startLevel));
        }
    }
};

auto tPacedZero = test("QualityGovernor/gpuTimesOfZeroAreNoTimes") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {};
    device.reported = [](double) { return 0.0; };
    device.gpuAt = [](int level) { return level == 3 ? 25.0 : 12.0; };

    run(governor, device, 20.0);
    check(governor.getLevel() == 2);
    check(governor.getMeasured().gpu == 0.0);
};

auto tPacedImplausible = test("QualityGovernor/anImpossibleGpuTimeIsNoTime") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {};
    device.reported = [](double) { return 5000.0; };

    check(run(governor, device, 60.0) == 0);
    check(governor.getMeasured().gpu == 0.0);
};

auto tPacedGap = test("QualityGovernor/aHiddenTabAndItsReturnAreIgnored") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {.reported = notReported};
    run(governor, device, 10.0);

    for (int hidden = 0; hidden < 5; ++hidden)
    {
        check(!governor.addFrame(FrameTimes {.interval = 30000.0, .cpu = 1.0}));

        for (int frame = 0; frame < 6; ++frame)
            check(!governor.addFrame(FrameTimes {.interval = 90.0, .cpu = 60.0}));

        check(run(governor, device, 5.0) == 0);
    }

    check(governor.getLevel() == 3);
};

auto tPacedStart = test("QualityGovernor/loadingAndStuttersAreIgnored") = []
{
    auto governor = makeGovernor();

    for (int frame = 0; frame < 8; ++frame)
        check(!governor.addFrame(FrameTimes {.interval = 400.0, .cpu = 390.0}));

    auto device = MadeUpDevice {.reported = notReported};

    for (int stutter = 0; stutter < 20; ++stutter)
    {
        check(run(governor, device, 1.0) == 0);
        check(!governor.addFrame(FrameTimes {.interval = 180.0, .cpu = 2.0}));
    }
};

auto tPacedRemove = test("QualityGovernor/aLevelLeftForGoodIsNotGoneBackTo") = []
{
    auto governor = makeGovernor();
    auto device = MadeUpDevice {};
    device.gpuAt = [](int) { return 40.0; };
    run(governor, device, 30.0);
    check(governor.getLevel() == 0);

    governor.removeLowestLevel();
    check(governor.getLevel() == 0 && governor.getNumLevels() == 3);

    device.gpuAt = [](int) { return 3.0; };
    run(governor, device, 300.0);
    check(governor.getLevel() == 2);
};
