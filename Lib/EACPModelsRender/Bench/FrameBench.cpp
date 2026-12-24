#include "FrameBench.h"

#include "../Capture/Still.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>

namespace EACPModels::Render
{
namespace Console = eacp::Console;
namespace Strings = eacp::Strings;
namespace Threads = eacp::Threads;

namespace
{
constexpr auto startupFramesReported = 5;
} // namespace

void addComparisonOptions(eacp::Args::Parser& cli, BenchSettings& settings)
{
    cli.flag("--rt",
             settings.rayTracing,
             "start with ray-traced lighting where the app would not");
    cli.flag("--no-rt", settings.noRayTracing, "no ray-traced lighting");
    cli.flag("--frame-times",
             settings.frameTimes,
             "show and print what the latest frames took");
    cli.flag("--adaptive-quality",
             settings.adaptiveQuality,
             "lower and raise the quality with the frame rate, as the web and "
             "phones do by default");
    cli.flag("--no-adaptive-quality",
             settings.noAdaptiveQuality,
             "keep the quality whatever the frame rate");
}

bool startsRayTraced(const BenchSettings& settings, bool appChoice)
{
    return !settings.noRayTracing && (settings.rayTracing || appChoice);
}

void addBenchOptions(eacp::Args::Parser& cli, BenchSettings& settings)
{
    addComparisonOptions(cli, settings);
    cli.option("--warmup", settings.warmupFrames, "frames drawn before timing");
    cli.flag("--bench-offscreen",
             settings.offscreen,
             "time --frames without a window, at any size in pixels");
    cli.option("--render-scale",
               settings.renderScale,
               "a fixed render scale, 0.25 to 1, upscaled to the window");
    cli.flag("--auto-scale",
             settings.autoScale,
             "pick the render scale from the window's pixels (the default)");
    cli.flag("--no-upscale", settings.noUpscale, "draw every pixel, no upscaler");
    cli.flag("--upscaler-fallback",
             settings.upscalerFallback,
             "use eacp's compute upscaler, not the platform's");
    cli.flag("--fullscreen", settings.fullScreen, "open full screen");
    cli.flag("--no-gi",
             settings.noGlobalIllumination,
             "no ray-traced global illumination");
    cli.option("--rt-profile",
               settings.rayTracingProfile,
               "Full, Balanced, Reduced or Mobile, not the app's own");
    cli.option("--rt-scale",
               settings.rayTracingScale,
               "the trace grid's share of the image, per axis");
    cli.option("--rt-soft-scale",
               settings.rayTracingSoftScale,
               "traced occlusion's and bounced light's share of the trace grid");
    cli.option("--rt-overlay-scale",
               settings.rayTracingOverlayScale,
               "traced glass reflections' share of the trace grid");
    cli.flag("--no-probe",
             settings.noReflectionProbe,
             "no captured reflections of the room");
    cli.flag("--no-shafts", settings.noLightShafts, "no light shafts");
    cli.flag("--no-dof", settings.noDepthOfField, "no depth of field");
    cli.flag("--no-bloom", settings.noBloom, "no bloom");
    cli.flag("--no-taa", settings.noTemporalAntialiasing, "no TAA");
    cli.flag("--no-shadows", settings.noShadows, "no shadow maps");
    cli.flag("--no-shadow-culling",
             settings.noShadowCulling,
             "every caster in every shadow map");
    cli.flag("--no-shadow-reuse",
             settings.noShadowReuse,
             "every shadow map drawn every frame");
    cli.option("--far-cascades-every",
               settings.farCascadeInterval,
               "frames between draws of the far shadow cascades");
    cli.option("--cascade-margin",
               settings.cascadeMargin,
               "how much wider the shadow cascades are fitted, 0.2 for 20%, to "
               "keep them as the camera moves");
    cli.option("--shadow-wind-every",
               settings.shadowWindInterval,
               "frames between moves of the shadows of what sways");
    cli.flag("--no-exposure", settings.noAutoExposure, "no auto-exposure");
    cli.flag("--no-water", settings.noWater, "no ripples or caustics");
    cli.flag(
        "--no-lens", settings.noLens, "no vignette, aberration, streaks or grain");
    cli.flag("--no-depth-priming",
             settings.noDepthPriming,
             "shade the surfaces hidden behind others too");
    cli.option("--light-cutoff",
               settings.lightCutoff,
               "the illuminance in lux where point and spot lights end, 0 for "
               "never");
}

void applyBenchSettings(RenderOptions& options, const BenchSettings& settings)
{
    if (settings.noUpscale)
        options.upscaling.enabled = false;

    if (settings.upscalerFallback)
        GPU::Device::shared().setUpscalerFallback(true);

    if (settings.rayTracingProfile)
        options.rayTracingTier =
            Blocks::makeRayTracingTier(*settings.rayTracingProfile);

    if (settings.rayTracingScale)
        options.rayTracingTier.resolutionScale = *settings.rayTracingScale;

    if (settings.rayTracingSoftScale)
        options.rayTracingTier.softLightingScale = *settings.rayTracingSoftScale;

    if (settings.rayTracingOverlayScale)
        options.rayTracingTier.overlayScale = *settings.rayTracingOverlayScale;

    if (settings.noRayTracing)
        setRayTracedLighting(options, false);

    if (settings.noGlobalIllumination)
        options.rtGlobalIllumination = false;

    if (settings.noLightShafts)
        options.lightShafts.enabled = false;

    if (settings.noDepthOfField)
        options.depthOfField.enabled = false;

    if (settings.noBloom)
        options.bloom.enabled = false;

    if (settings.noTemporalAntialiasing)
        options.temporalAntialiasing.enabled = false;

    if (settings.noShadows)
        options.shadows.enabled = false;

    if (settings.noShadowCulling)
        options.shadows.cullCasters = false;

    if (settings.noShadowReuse)
        options.shadows.reuseMaps = false;

    if (settings.farCascadeInterval.has_value())
        options.shadows.farCascadeInterval = *settings.farCascadeInterval;

    if (settings.cascadeMargin.has_value())
        options.shadows.cascadeMargin = *settings.cascadeMargin;

    if (settings.shadowWindInterval.has_value())
        options.shadows.windInterval = *settings.shadowWindInterval;

    if (settings.noAutoExposure)
        options.autoExposure.enabled = false;

    if (settings.noWater)
        options.water.enabled = false;

    if (settings.noLens)
        options.lens.enabled = false;

    if (settings.noDepthPriming)
        options.primeSceneDepth = false;

    if (settings.lightCutoff.has_value())
        options.lightCutoff = *settings.lightCutoff;
}

int renderBench(GPU::GPUView& view,
                const BenchSettings& settings,
                const std::function<bool()>& hasReported,
                int width,
                int height)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("bench: no GPU device");
        return 1;
    }

    constexpr auto startupFrames = 10;
    constexpr auto runsBeforeGivingUp = 4;
    constexpr auto frameDelta = 1.0 / 60.0;
    auto framesPerRun = startupFrames + settings.warmupFrames + settings.frames;
    auto mostFrames = runsBeforeGivingUp * framesPerRun;
    auto time = Threads::FrameTime {};
    prepareOffscreen(view, width, height);

    for (int frame = 0; frame < mostFrames && !hasReported(); ++frame)
    {
        time.time += frameDelta;
        time.delta = frameDelta;
        view.update(time);
        view.renderToImage(1.f);
    }

    if (hasReported())
        return 0;

    Console::print(Strings::format("bench: no result after {} frames, the drawn "
                                   "size or the upscaler kept changing",
                                   mostFrames));
    return 1;
}

int reportUnreadyBenchView()
{
    Console::print("bench: the view failed to load its scene, nothing to time");
    return 1;
}

int reportMissingBenchFrames()
{
    Console::print("bench: --bench-offscreen needs --frames, the number of frames "
                   "to time, as --frames 600");
    return 2;
}

std::optional<float> fixedRenderScaleOf(const BenchSettings& settings)
{
    if (settings.noUpscale)
        return 1.f;

    return settings.autoScale ? std::nullopt : settings.renderScale;
}

BenchFrame describeDrawnFrame(const Renderer& renderer,
                              const RenderOptions& options,
                              Graphics::Point pixelSize)
{
    auto drawn = BenchFrame {};
    drawn.output = {static_cast<int>(pixelSize.x), static_cast<int>(pixelSize.y)};
    drawn.input = drawn.output;
    drawn.upscales = options.upscales();

    if (drawn.upscales)
    {
        const auto& upscaling = renderer.temporalUpscaling();
        drawn.input = upscaling.getInputSize();
        drawn.renderScale = Blocks::clampRenderScale(options.renderScale);
        drawn.native = upscaling.isNative();
    }

    return drawn;
}

std::string describeBenchFrame(const BenchFrame& frame)
{
    auto upscaler = !frame.upscales ? "no upscaler"
                    : frame.native  ? "native upscaler"
                                    : "fallback upscaler";

    return Strings::format("input {}x{} px, output {}x{} px, render scale {:.2f}, "
                           "{}",
                           frame.input.width,
                           frame.input.height,
                           frame.output.width,
                           frame.output.height,
                           frame.renderScale,
                           upscaler);
}

void TimingSeries::add(double milliseconds)
{
    samples.add(milliseconds);
    total += milliseconds;
}

double TimingSeries::mean() const
{
    return samples.isEmpty() ? 0.0 : total / samples.size();
}

std::string TimingSeries::describe() const
{
    return Strings::format("avg {:7.2f}  p50 {:7.2f}  p95 {:7.2f}  max {:7.2f} ms",
                           mean(),
                           samples.median(),
                           samples.percentile(0.95),
                           samples.maximum());
}

std::string describeSceneDraws(const SceneDraws& draws)
{
    auto scene = Strings::format("{} draws of {} instances, {} draws and {} "
                                 "instances culled",
                                 draws.draws,
                                 draws.instances,
                                 draws.culledDraws,
                                 draws.culledInstances);
    const auto& shadows = draws.shadows;

    if (shadows.mapsDrawn + shadows.mapsReused == 0)
        return scene;

    return scene
           + Strings::format("; {} shadow maps drawn and {} reused, {} draws of {} "
                             "instances, {} draws and {} instances culled",
                             shadows.mapsDrawn,
                             shadows.mapsReused,
                             shadows.draws,
                             shadows.instances,
                             shadows.culledDraws,
                             shadows.culledInstances);
}

FrameBench::FrameBench(std::string appName, const BenchSettings& settingsToUse)
    : name(std::move(appName))
    , settings(settingsToUse)
    , warmupUntil(settingsToUse.warmupFrames)
{
}

void FrameBench::print(const std::string& line) const
{
    Console::print(Strings::format("{} bench: {}", name, line));
}

bool FrameBench::isActive() const
{
    return settings.isTimed() && !finished;
}

bool FrameBench::isTiming() const
{
    return framesSeen > warmupUntil;
}

void FrameBench::beginUpdate()
{
    stage.restart();
}

void FrameBench::endUpdate()
{
    if (isTiming())
        update.add(stage.elapsedMilliseconds());
}

void FrameBench::beginRender()
{
    if (framesSeen > 0 && isTiming())
        interval.add(sinceLastFrame.elapsedMilliseconds());

    sinceLastFrame.restart();
    stage.restart();
}

void FrameBench::endRender(const BenchFrame& frame, const SceneDraws& draws)
{
    auto renderMilliseconds = stage.elapsedMilliseconds();
    lastDraws = draws;
    ++framesSeen;

    if (framesSeen <= startupFramesReported)
        reportStartup(renderMilliseconds);

    restartOnChange(frame);

    if (!isTiming())
        return;

    render.add(renderMilliseconds);
    collectGpuTimings();

    if (++framesTimed >= settings.frames)
        reportAndQuit();
}

void FrameBench::reportStartup(double renderMilliseconds)
{
    startupRenders.add(renderMilliseconds);

    if (framesSeen == 1)
        print(Strings::format("first frame {:.0f} ms after the view was made",
                              sinceStart.elapsedMilliseconds()));

    if (framesSeen < startupFramesReported)
        return;

    auto line = std::string {"first frames' render CPU ms:"};

    for (auto milliseconds: startupRenders)
        line += Strings::format(" {:.1f}", milliseconds);

    print(line);
}

void FrameBench::restartOnChange(const BenchFrame& frame)
{
    if (frame == lastFrame)
        return;

    lastFrame = frame;
    print(Strings::format("frame {}: {}, timing restarts after warm-up",
                          framesSeen,
                          describeBenchFrame(frame)));

    warmupUntil = framesSeen + settings.warmupFrames;
    framesTimed = 0;
    interval = {};
    update = {};
    render = {};
    gpuFrame = {};
    gpuUnlabelled = {};
    passes.clear();
}

TimingSeries& FrameBench::passSeries(const std::string& label)
{
    for (auto& [passLabel, series]: passes)
        if (passLabel == label)
            return series;

    passes.add({label, TimingSeries {}});
    return passes.back().second;
}

void FrameBench::collectGpuTimings()
{
    const auto& timings = GPU::Device::shared().lastFrameTimings();

    if (timings.frameIndex == 0 || timings.frameIndex == gpuFrameRead)
        return;

    gpuFrameRead = timings.frameIndex;
    gpuFrame.add(timings.milliseconds);

    auto perLabel = Vector<std::pair<std::string, double>> {};
    auto labelled = 0.0;

    for (const auto& pass: timings.passes)
    {
        labelled += pass.milliseconds;
        auto found = std::find_if(perLabel.begin(),
                                  perLabel.end(),
                                  [&](const auto& entry)
                                  { return entry.first == pass.label; });

        if (found != perLabel.end())
            found->second += pass.milliseconds;
        else
            perLabel.add({pass.label, pass.milliseconds});
    }

    for (const auto& [label, milliseconds]: perLabel)
        passSeries(label).add(milliseconds);

    gpuUnlabelled.add(std::max(timings.milliseconds - labelled, 0.0));
}

void FrameBench::reportAndQuit()
{
    finished = true;

    print(Strings::format("{}, {} frames after {} warm-up",
                          describeBenchFrame(lastFrame),
                          framesTimed,
                          settings.warmupFrames));
    print("frame interval  " + interval.describe());
    print("update CPU      " + update.describe());
    print("render CPU      " + render.describe());
    print("GPU frame       " + gpuFrame.describe());

    std::sort(passes.begin(),
              passes.end(),
              [](const auto& a, const auto& b)
              { return a.second.mean() > b.second.mean(); });

    auto frames = std::max(gpuFrame.samples.size(), 1);

    for (const auto& [label, series]: passes)
        print(Strings::format("  GPU {:<26} avg {:6.2f} ms (in {}/{} frames), p95 "
                              "{:6.2f}",
                              label,
                              series.total / frames,
                              series.samples.size(),
                              frames,
                              series.samples.percentile(0.95)));

    print("  GPU (unlabelled)              " + gpuUnlabelled.describe());

    if (lastDraws.draws > 0)
        print("last frame: " + describeSceneDraws(lastDraws));

    settings.whenReported();
}
} // namespace EACPModels::Render
