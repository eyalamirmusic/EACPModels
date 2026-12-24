#pragma once

#include "../DeviceQuality.h"
#include "../Renderer.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/Graphics/Graphics.h>

#include <functional>
#include <memory>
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

    // Times off-screen instead of in a window; runBenchedApp honours it.
    bool offscreen = false;

    // Called once the summary is printed.
    std::function<void()> whenReported = [] { eacp::Apps::quit(0); };

    // A fixed render scale; without one it follows the output's pixel count.
    std::optional<float> renderScale;
    bool autoScale = false;
    bool noUpscale = false;
    bool upscalerFallback = false;
    bool fullScreen = false;
    bool rayTracing = false;
    bool noRayTracing = false;
    bool noGlobalIllumination = false;

    // The ray tracing tier of a profile instead of the app's, and scales over
    // whichever tier is drawn.
    std::optional<Blocks::RayTracingProfile> rayTracingProfile;
    std::optional<float> rayTracingScale;
    std::optional<float> rayTracingSoftScale;
    std::optional<float> rayTracingOverlayScale;
    bool noReflectionProbe = false;
    bool noLightShafts = false;
    bool noDepthOfField = false;
    bool noBloom = false;
    bool noTemporalAntialiasing = false;
    bool noShadows = false;
    bool noShadowCulling = false;
    bool noShadowReuse = false;
    std::optional<int> farCascadeInterval;
    std::optional<float> cascadeMargin;
    std::optional<int> shadowWindInterval;
    bool noAutoExposure = false;
    bool noWater = false;
    bool noLens = false;
    bool noDepthPriming = false;
    std::optional<float> lightCutoff;

    // Shows the frame times of an untimed run (Controls::FrameReadout).
    bool frameTimes = false;

    // Quality that follows the frame rate whatever the device, or on none
    // (AdaptiveQuality).
    bool adaptiveQuality = false;
    bool noAdaptiveQuality = false;
};

// Times a view whose FrameBench has these settings off-screen, drawing width by
// height pixels whatever the display fits, until hasReported says its summary
// is printed, and returns the exit code: 1 with a message when the drawn size
// or the upscaler keeps changing and the timing never finishes. Each frame
// waits for the GPU and reads the picture back, so the frame interval it
// prints is longer than a window's; the CPU and GPU times leave that out.
int renderBench(GPU::GPUView& view,
                const BenchSettings& settings,
                const std::function<bool()>& hasReported,
                int width,
                int height);

// Says that --bench-offscreen needs --frames and returns the exit code.
int reportMissingBenchFrames();

// Says that the view has nothing to time and returns the exit code.
int reportUnreadyBenchView();

// runBenchedApp, except that off-screen a view isReady refuses is not timed.
template <typename View, typename IsReady, typename... Args>
int runBenchedAppIfReady(const Graphics::WindowOptions& options,
                         BenchSettings& settings,
                         IsReady&& isReady,
                         Args&&... args)
{
    if (!settings.offscreen)
        return Graphics::runWindowedApp<View>(options, std::forward<Args>(args)...);

    if (!settings.isTimed())
        return reportMissingBenchFrames();

    auto reported = std::make_shared<bool>(false);
    settings.whenReported = [reported] { *reported = true; };
    auto view = View {std::forward<Args>(args)...};

    if (!isReady(view))
        return reportUnreadyBenchView();

    return renderBench(
        view,
        settings,
        [reported] { return *reported; },
        options.width,
        options.height);
}

// Opens View(args...) in a window, or, where the settings ask for it, times it
// off-screen at the window's size in pixels. Pass the same settings object
// among args, for the view's FrameBench.
template <typename View, typename... Args>
int runBenchedApp(const Graphics::WindowOptions& options,
                  BenchSettings& settings,
                  Args&&... args)
{
    return runBenchedAppIfReady<View>(
        options,
        settings,
        [](const View&) { return true; },
        std::forward<Args>(args)...);
}

// Those a demo with no other bench options takes: --rt, --no-rt,
// --frame-times, --adaptive-quality and --no-adaptive-quality.
void addComparisonOptions(eacp::Args::Parser& cli, BenchSettings& settings);

// Whether to start ray traced: off for --no-rt, on for --rt, and the app's own
// choice for neither.
bool startsRayTraced(const BenchSettings& settings, bool appChoice);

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
// with the last frame's draws, and calls whenReported, which quits the app.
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
