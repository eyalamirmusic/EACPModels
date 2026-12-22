#pragma once

#include "../DeviceQuality.h"
#include "../Renderer.h"

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Time.h>

#include <optional>
#include <string>
#include <utility>

namespace EACPModels::Render
{
namespace Time = eacp::Time;

// What a windowed demo turns off and how it renders, and, when frames is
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
    bool noGlobalIllumination = false;

    // The ray tracing tier of a profile instead of the app's, and scales over
    // whichever tier is drawn.
    std::optional<Blocks::RayTracingProfile> rayTracingProfile;
    std::optional<float> rayTracingScale;
    std::optional<float> rayTracingSoftScale;
    std::optional<float> rayTracingOverlayScale;
    bool noLightShafts = false;
    bool noDepthOfField = false;
    bool noBloom = false;
    bool noTemporalAntialiasing = false;
    bool noShadows = false;
    bool noShadowCulling = false;
    bool noShadowReuse = false;
    std::optional<int> farCascadeInterval;
    bool noAutoExposure = false;
    bool noWater = false;
    bool noLens = false;
    bool noDepthPriming = false;
    std::optional<float> lightCutoff;
};

// Every setting but frames as a command line option (--no-rt, --warmup...);
// what an app means by --frames is its own.
void addBenchOptions(eacp::Args::Parser& cli, BenchSettings& settings);

// Turns off in options what the settings leave out.
void applyBenchSettings(RenderOptions& options, const BenchSettings& settings);

// The scale the settings hold the app to, or none to choose it per frame.
std::optional<float> fixedRenderScaleOf(const BenchSettings& settings);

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

// What the renderer's last render() drew at, for a target of pixelSize.
BenchFrame describeDrawnFrame(const Renderer& renderer,
                              const RenderOptions& options,
                              Graphics::Point pixelSize);

std::string describeBenchFrame(const BenchFrame& frame);

// "812 draws of 3400 instances, 96 draws and 2210 instances culled", then
// the same for the shadow maps where there are any.
std::string describeSceneDraws(const SceneDraws& draws);

// Milliseconds, with their mean as well as Time::Samples' percentiles.
struct TimingSeries
{
    void add(double milliseconds);
    double mean() const;
    std::string describe() const;

    Time::Samples samples;
    double total = 0.0;
};

// Times a window's frames: the interval between them, update and render on
// the CPU, and the whole frame and each labelled pass on the GPU, read back a
// few frames late from GPU::Device::lastFrameTimings(). After the warm-up
// and the timed frames it prints a summary, each line after "<app> bench:",
// with the last frame's draws, and quits the app.
class FrameBench
{
public:
    FrameBench(std::string appName, const BenchSettings& settingsToUse);

    bool isActive() const;

    void beginUpdate();
    void endUpdate();

    void beginRender();
    void endRender(const BenchFrame& frame, const SceneDraws& draws = {});

private:
    void print(const std::string& line) const;
    bool isTiming() const;
    void collectGpuTimings();
    TimingSeries& passSeries(const std::string& label);
    void reportStartup(double renderMilliseconds);
    void reportAndQuit();
    void restartOnChange(const BenchFrame& frame);

    std::string name;
    BenchSettings settings;
    BenchFrame lastFrame;
    SceneDraws lastDraws;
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
} // namespace EACPModels::Render
