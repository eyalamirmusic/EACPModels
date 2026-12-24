#include "FrameMonitor.h"

#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <map>
#include <numeric>
#include <utility>

namespace EACPModels::Render
{
namespace Strings = eacp::Strings;

double TimingSummary::perSecond() const
{
    return average > 0.0 ? 1000.0 / average : 0.0;
}

std::string TimingSummary::describe() const
{
    if (count == 0)
        return "none";

    return Strings::format(
        "avg {:.2f}  p50 {:.2f}  p95 {:.2f} ms", average, median, percentile95);
}

RollingTimings::RollingTimings(int mostToKeep)
    : capacity(std::max(mostToKeep, 1))
{
}

void RollingTimings::add(double milliseconds)
{
    if (!isFull())
    {
        values.add(milliseconds);
        return;
    }

    values[oldest] = milliseconds;
    oldest = (oldest + 1) % capacity;
}

void RollingTimings::clear()
{
    values.clear();
    oldest = 0;
}

int RollingTimings::size() const
{
    return static_cast<int>(values.size());
}

bool RollingTimings::isFull() const
{
    return size() == capacity;
}

TimingSummary RollingTimings::summary() const
{
    if (values.empty())
        return {};

    auto samples = eacp::Time::Samples {};

    for (auto milliseconds: values)
        samples.add(milliseconds);

    return {.count = size(),
            .average = std::accumulate(values.begin(), values.end(), 0.0) / size(),
            .median = samples.median(),
            .percentile95 = samples.percentile(0.95)};
}

FrameMonitor::FrameMonitor(int framesToKeep)
    : framesKept(framesToKeep)
    , intervals(framesToKeep)
    , cpuFrames(framesToKeep)
    , gpuFrames(framesToKeep)
{
}

void FrameMonitor::beginUpdate()
{
    stage.restart();
}

void FrameMonitor::endUpdate()
{
    updateMilliseconds += stage.elapsedMilliseconds();
}

void FrameMonitor::beginRender()
{
    currentInterval = sinceLastRender.elapsedMilliseconds();
    sinceLastRender.restart();
    stage.restart();
}

void FrameMonitor::endRender()
{
    auto cpuMilliseconds =
        std::exchange(updateMilliseconds, 0.0) + stage.elapsedMilliseconds();

    if (std::exchange(hasLastRender, true))
    {
        latestFrame = {.interval = currentInterval, .cpu = cpuMilliseconds};
        addFrame(currentInterval, cpuMilliseconds);
    }

    collectGpuFrame();
}

std::optional<Blocks::QualityGovernor::FrameTimes> FrameMonitor::takeLatestFrame()
{
    return std::exchange(latestFrame, std::nullopt);
}

void FrameMonitor::addFrame(double intervalMilliseconds, double cpuMilliseconds)
{
    if (intervalMilliseconds > longestInterval)
        return restart();

    intervals.add(intervalMilliseconds);
    cpuFrames.add(cpuMilliseconds);
}

void FrameMonitor::addGpuFrame(const eacp::GPU::FrameTimings& frame)
{
    gpuFrames.add(frame.milliseconds);

    auto perLabel = std::map<std::string, double> {};

    for (const auto& [label, timings]: gpuPasses)
        perLabel[label] = 0.0;

    for (const auto& pass: frame.passes)
        perLabel[pass.label] += pass.milliseconds;

    for (const auto& [label, milliseconds]: perLabel)
        passTimings(label).add(milliseconds);
}

void FrameMonitor::collectGpuFrame()
{
    const auto& timings = eacp::GPU::Device::shared().lastFrameTimings();

    if (timings.frameIndex == 0 || timings.frameIndex == gpuFrameRead)
        return;

    gpuFrameRead = timings.frameIndex;
    addGpuFrame(timings);

    if (latestFrame)
        latestFrame->gpu = timings.milliseconds;
}

RollingTimings& FrameMonitor::passTimings(const std::string& label)
{
    for (auto& [passLabel, timings]: gpuPasses)
        if (passLabel == label)
            return timings;

    // A pass first drawn now took nothing in the frames before.
    auto timings = RollingTimings {framesKept};

    for (int frame = 1; frame < gpuFrames.size(); ++frame)
        timings.add(0.0);

    gpuPasses.add({label, timings});
    return gpuPasses.back().second;
}

std::string FrameMonitor::describeGpuPasses() const
{
    auto averages = Vector<std::pair<std::string, double>> {};

    for (const auto& [label, timings]: gpuPasses)
        averages.add({label, timings.summary().average});

    std::sort(averages.begin(),
              averages.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });

    auto line = std::string {};

    for (const auto& [label, average]: averages)
        line +=
            Strings::format("{}{} {:.2f}", line.empty() ? "" : ", ", label, average);

    return line;
}

void FrameMonitor::restart()
{
    intervals.clear();
    cpuFrames.clear();
    gpuFrames.clear();
    gpuPasses.clear();
    hasLastRender = false;
}

bool FrameMonitor::isSettled() const
{
    return intervals.isFull();
}

TimingSummary FrameMonitor::interval() const
{
    return intervals.summary();
}

TimingSummary FrameMonitor::cpu() const
{
    return cpuFrames.summary();
}

TimingSummary FrameMonitor::gpu() const
{
    return gpuFrames.summary();
}

Vector<std::string> FrameMonitor::describe() const
{
    auto frames = interval();
    auto lines = Vector<std::string> {};
    lines.add(Strings::format(
        "{:.1f} fps over {} frames", frames.perSecond(), frames.count));
    lines.add("Frame  " + frames.describe());
    lines.add("CPU  " + cpu().describe());
    lines.add(
        "GPU  "
        + (gpuFrames.size() > 0 ? gpu().describe() : std::string {"not reported"}));
    return lines;
}
} // namespace EACPModels::Render
