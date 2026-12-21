#pragma once

#include "VaultLook.h"

#include <eacp/Core/Utils/Time.h>

#include <optional>
#include <string>
#include <utility>

namespace VaultDemo
{
// What the windowed app turns off and how it renders, and, when frames is
// above zero, how many frames it times before printing a summary and quitting.
struct BenchSettings
{
    bool isTimed() const { return frames > 0; }

    int frames = 0;
    int warmupFrames = 120;

    // A fixed render scale; without one it follows the output's pixel count.
    std::optional<float> renderScale;
    bool autoScale = false;
    bool noUpscale = false;
    bool upscalerFallback = false;
    bool fullScreen = false;
    bool noRayTracing = false;
    bool noLightShafts = false;
    bool noDepthOfField = false;
    bool noBloom = false;
    bool noTemporalAntialiasing = false;
    bool noShadows = false;
    bool noAutoExposure = false;
};

// What a frame was drawn at: the scene's input size, the output's, and how
// it was upscaled between them.
struct BenchFrame
{
    bool operator==(const BenchFrame&) const = default;

    Blocks::UpscaleSize input;
    Blocks::UpscaleSize output;
    float renderScale = 1.f;
    bool upscales = false;
    bool native = false;
};

std::string describeBenchFrame(const BenchFrame& frame);

// Milliseconds, with their mean as well as Time::Samples' percentiles.
struct TimingSeries
{
    void add(double milliseconds);
    double mean() const;
    std::string describe() const;

    Time::Samples samples;
    double total = 0.0;
};

// Times the window's frames: the interval between them, update and render on
// the CPU, and the whole frame and each labelled pass on the GPU, read back a
// few frames late from GPU::Device::lastFrameTimings(). After the warm-up
// and the timed frames it prints a summary and quits the app.
class FrameBench
{
public:
    explicit FrameBench(const BenchSettings& settingsToUse);

    bool isActive() const;

    void beginUpdate();
    void endUpdate();

    void beginRender();
    void endRender(const BenchFrame& frame);

private:
    bool isTiming() const;
    void collectGpuTimings();
    TimingSeries& passSeries(const std::string& label);
    void reportStartup(double renderMilliseconds);
    void reportAndQuit();
    void restartOnChange(const BenchFrame& frame);

    BenchSettings settings;
    BenchFrame lastFrame;
    int warmupUntil = 0;
    Time::Stopwatch sinceStart;
    Time::Stopwatch sinceLastFrame;
    Time::Stopwatch stage;
    int framesSeen = 0;
    int framesTimed = 0;
    std::uint64_t gpuFrameRead = 0;
    bool finished = false;

    TimingSeries interval;
    TimingSeries update;
    TimingSeries render;
    TimingSeries gpuFrame;
    TimingSeries gpuUnlabelled;
    Vector<std::pair<std::string, TimingSeries>> passes;
    Vector<double> startupRenders;
};

// Prints the time importing the vault takes and the time a frame of the
// fly-through takes, read back.
int runBenchmark(const std::optional<FilePath>& file);
} // namespace VaultDemo
