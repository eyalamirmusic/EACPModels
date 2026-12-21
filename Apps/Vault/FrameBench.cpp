#include "FrameBench.h"
#include "VaultView.h"

#include <eacp/Core/App/App.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>

namespace VaultDemo
{
namespace
{
constexpr auto startupFramesReported = 5;
constexpr auto benchWidth = 480;
constexpr auto benchHeight = 270;

void print(const std::string& line)
{
    Console::print("Vault bench: " + line);
}
} // namespace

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

FrameBench::FrameBench(const BenchSettings& settingsToUse)
    : settings(settingsToUse)
    , warmupUntil(settingsToUse.warmupFrames)
{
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

void FrameBench::endRender(const BenchFrame& frame)
{
    auto renderMilliseconds = stage.elapsedMilliseconds();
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
    for (auto& [name, series]: passes)
        if (name == label)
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
    Apps::quit(0);
}

int runBenchmark(const std::optional<FilePath>& file)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("Vault --bench: no GPU device");
        return 1;
    }

    auto view = VaultView {file};
    view.setBounds({0.f,
                    0.f,
                    static_cast<float>(benchWidth),
                    static_cast<float>(benchHeight)});

    if (!view.isLoaded())
    {
        Console::print(Strings::format("Vault --bench: {}", view.loadError()));
        return 1;
    }

    auto importMilliseconds =
        Time::millisecondsPerRun(0, 3, [] { std::ignore = importVault(); });
    Console::print(Strings::format(
        "Vault --bench: Vault.glb imported, textures transcoded: {:.1f} ms",
        importMilliseconds));

    view.followFlyThrough();
    auto milliseconds = Time::millisecondsPerRun(
        2, 10, [&] { std::ignore = view.renderToImage(1.f); });
    Console::print(Strings::format(
        "Vault --bench: {}x{} off-screen frame with read-back: {:.2f} ms "
        "({:.0f} fps)",
        benchWidth,
        benchHeight,
        milliseconds,
        milliseconds > 0.0 ? 1000.0 / milliseconds : 0.0));
    return 0;
}
} // namespace VaultDemo
