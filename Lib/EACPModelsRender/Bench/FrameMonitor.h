#pragma once

#include <EACPModels/Common.h>
#include <EACPModelsBlocks/Quality/QualityGovernor.h>

#include <eacp/Core/Utils/Time.h>
#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace EACPModels::Render
{
// Timings in milliseconds; all zero for none.
struct TimingSummary
{
    double perSecond() const;

    // "avg 8.33  p50 8.33  p95 9.10 ms", or "none".
    std::string describe() const;

    int count = 0;
    double average = 0.0;
    double median = 0.0;
    double percentile95 = 0.0;
};

// The latest timings, up to a count.
class RollingTimings
{
public:
    explicit RollingTimings(int mostToKeep);

    void add(double milliseconds);
    void clear();

    int size() const;
    bool isFull() const;
    TimingSummary summary() const;

private:
    int capacity;
    int oldest = 0;
    Vector<double> values;
};

// What the last few seconds' frames took, for a running app to show; FrameBench
// times a fixed number of them and quits. Works wherever frames are drawn, the
// web included. The interval between frames follows the display's refresh, so
// one at the refresh interval says the app is at least that fast. Of the GPU's
// time there is none where the device does not report it.
class FrameMonitor
{
public:
    explicit FrameMonitor(int framesToKeep = 240);

    // Around a frame's update, if it has one, then around its render.
    void beginUpdate();
    void endUpdate();
    void beginRender();
    void endRender();

    // A longer interval is a hidden tab or a stopped window rather than a slow
    // frame, and starts the timings again.
    static constexpr auto longestInterval = 2000.0;

    void addFrame(double intervalMilliseconds, double cpuMilliseconds);
    void addGpuFrame(const eacp::GPU::FrameTimings& frame);

    // What the last frame between beginRender and endRender took, given once,
    // a pause included. Its GPU time is the newest report's, 0 for none new.
    std::optional<Blocks::QualityGovernor::FrameTimes> takeLatestFrame();

    // Starts again, as after a change of what is drawn.
    void restart();

    // Every frame kept has been drawn since the start.
    bool isSettled() const;

    TimingSummary interval() const;
    TimingSummary cpu() const;
    TimingSummary gpu() const;

    // The frame rate and interval, the CPU's time and the GPU's, a line each.
    Vector<std::string> describe() const;

    // "Scene 4.10, Bloom 0.52": each labelled pass's average milliseconds a
    // frame, the longest first; empty where the GPU's time is not reported.
    std::string describeGpuPasses() const;

private:
    void collectGpuFrame();
    RollingTimings& passTimings(const std::string& label);

    int framesKept;
    RollingTimings intervals;
    RollingTimings cpuFrames;
    RollingTimings gpuFrames;
    Vector<std::pair<std::string, RollingTimings>> gpuPasses;

    eacp::Time::Stopwatch sinceLastRender;
    eacp::Time::Stopwatch stage;
    bool hasLastRender = false;
    double currentInterval = 0.0;
    double updateMilliseconds = 0.0;
    std::uint64_t gpuFrameRead = 0;
    std::optional<Blocks::QualityGovernor::FrameTimes> latestFrame;
};
} // namespace EACPModels::Render
