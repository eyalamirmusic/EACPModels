#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Maths/Maths.h>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;

namespace
{
bool isClose(double value, double wanted)
{
    return eacp::Maths::nearlyEqual(value, wanted, 0.0001);
}

eacp::GPU::FrameTimings gpuFrame(double milliseconds)
{
    auto frame = eacp::GPU::FrameTimings {};
    frame.milliseconds = milliseconds;
    return frame;
}
} // namespace

auto tRollingEmpty = test("FrameMonitor/noTimingsSummariseAsZero") = []
{
    auto summary = RollingTimings {4}.summary();
    check(summary.count == 0);
    check(summary.average == 0.0 && summary.median == 0.0);
    check(summary.percentile95 == 0.0);
    check(summary.perSecond() == 0.0, "no division by zero");
    check(summary.describe() == "none");
};

auto tRollingSummary = test("FrameMonitor/summaryGivesMeanMedianAndP95") = []
{
    auto timings = RollingTimings {200};

    for (int i = 100; i >= 0; --i)
        timings.add(i);

    timings.add(1000.0);

    auto summary = timings.summary();
    check(summary.count == 102);
    check(isClose(summary.average, 6050.0 / 102.0));
    check(isClose(summary.median, 50.5));
    check(isClose(summary.percentile95, 95.95));
    check(isClose(summary.perSecond(), 102000.0 / 6050.0));
};

auto tRollingDropsOldest = test("FrameMonitor/theOldestTimingsRollOut") = []
{
    auto timings = RollingTimings {3};

    for (auto milliseconds: {100.0, 100.0, 1.0})
        timings.add(milliseconds);

    check(timings.isFull());

    timings.add(2.0);
    timings.add(3.0);
    check(timings.size() == 3);
    check(isClose(timings.summary().average, 2.0));
    check(isClose(timings.summary().median, 2.0));

    timings.add(4.0);
    check(isClose(timings.summary().average, 3.0), "wraps round again");

    timings.clear();
    check(timings.size() == 0 && !timings.isFull());

    timings.add(7.0);
    check(isClose(timings.summary().average, 7.0));
};

auto tMonitorPause = test("FrameMonitor/aPauseStartsTheTimingsAgain") = []
{
    auto monitor = FrameMonitor {4};

    for (int i = 0; i < 4; ++i)
        monitor.addFrame(10.0, 2.0);

    monitor.addGpuFrame(gpuFrame(5.0));
    check(monitor.isSettled());
    check(isClose(monitor.interval().perSecond(), 100.0));
    check(isClose(monitor.cpu().median, 2.0));
    check(isClose(monitor.gpu().median, 5.0));

    monitor.addFrame(FrameMonitor::longestInterval + 1.0, 2.0);
    check(monitor.interval().count == 0 && monitor.cpu().count == 0);
    check(monitor.gpu().count == 0 && !monitor.isSettled());
};

auto tMonitorDescribe = test("FrameMonitor/describesFramesWithoutGpuTimes") = []
{
    auto monitor = FrameMonitor {4};
    monitor.addFrame(20.0, 3.0);
    monitor.addFrame(20.0, 3.0);

    auto lines = monitor.describe();
    check(lines.size() == 4);
    check(lines[0] == "50.0 fps over 2 frames");
    check(lines[1] == "Frame  avg 20.00  p50 20.00  p95 20.00 ms");
    check(lines[2] == "CPU  avg 3.00  p50 3.00  p95 3.00 ms");
    check(lines[3] == "GPU  not reported");

    monitor.addGpuFrame(gpuFrame(4.0));
    check(monitor.describe()[3] == "GPU  avg 4.00  p50 4.00  p95 4.00 ms");
    check(monitor.describeGpuPasses().empty(), "no pass had a label");
};

auto tMonitorPasses = test("FrameMonitor/passesAverageOverEveryFrame") = []
{
    auto monitor = FrameMonitor {4};
    auto first = gpuFrame(6.0);
    first.passes.add({"Shadows", 1.0});
    first.passes.add({"Shadows", 1.0});
    first.passes.add({"Scene", 4.0});
    monitor.addGpuFrame(first);
    check(monitor.describeGpuPasses() == "Scene 4.00, Shadows 2.00",
          "a label's passes in a frame add up");

    auto second = gpuFrame(10.0);
    second.passes.add({"Scene", 4.0});
    second.passes.add({"Bloom", 6.0});
    monitor.addGpuFrame(second);
    check(monitor.describeGpuPasses() == "Scene 4.00, Bloom 3.00, Shadows 1.00",
          "a pass absent from a frame took nothing in it");
};
