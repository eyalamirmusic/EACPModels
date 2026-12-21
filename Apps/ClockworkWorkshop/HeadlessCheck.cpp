#include "HeadlessCheck.h"

#include "WorkshopView.h"

#include <EACPModelsBlocks/Quality/DeviceLimits.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Time.h>

#include <algorithm>

namespace ClockworkWorkshopDemo
{
namespace
{
constexpr auto skippedExitCode = 77;
constexpr auto checkWidth = 480;
constexpr auto checkHeight = 270;
constexpr auto checkpoints = 4;
constexpr auto tracedSettleFrames = 3;
constexpr auto temporalSettleFrames = 2;
constexpr auto changeTolerance = 0.06f;
constexpr auto darkenThreshold = 0.03f;
constexpr auto blownOutBrightness = 0.97f;
constexpr auto emissiveBrightness = 0.85f;
constexpr auto haloReach = 18;
constexpr auto minimumEmissive = 0.0005f;
constexpr auto minimumHalo = 0.01f;
constexpr auto haloContrast = 3.f;
constexpr auto hazeLimit = 0.02f;
constexpr auto bloomDarkenLimit = 1.5f / 255.f;
constexpr auto darkBrightness = 0.08f;
constexpr auto darkRiseLimit = 0.01f;

struct Exposure
{
    float mean = 0.f;
    float blownOut = 0.f;
};

Exposure measureExposure(const Graphics::Image& image)
{
    auto result = Exposure {};

    if (!image.isValid())
        return result;

    auto total = 0.0;
    auto blown = 0;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto value = brightness(image.at(x, y));
            total += value;
            blown += value > blownOutBrightness ? 1 : 0;
        }

    auto count = static_cast<float>(image.width() * image.height());
    result.mean = static_cast<float>(total) / count;
    result.blownOut = static_cast<float>(blown) / count;
    return result;
}

void saveFrame(const Graphics::Image& image,
               const std::optional<FilePath>& directory,
               const std::string& label)
{
    if (!directory || !image.isValid())
        return;

    Files::createDirectories(*directory);
    image.save(*directory / Strings::format("Workshop-{}.png", label));
}

void report(const std::string& line, bool passed)
{
    Console::print(Strings::format("  {:<64} [{}]", line, passed ? "PASS" : "FAIL"));
}

bool hasMorphTargets(const Model& model)
{
    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
            if (!primitive.morphTargets.empty())
                return true;

    return false;
}

int countLights(const Vector<PunctualLight>& lights, LightType type)
{
    return static_cast<int>(std::ranges::count_if(
        lights, [type](const PunctualLight& light) { return light.type == type; }));
}

int countMaterials(const Model& model, bool (*has)(const Material&))
{
    return static_cast<int>(std::ranges::count_if(model.materials, has));
}

// The camera flies its path twice per loop, so the second half of the
// checkpoints sits half a step later: together they see as many places on
// it as there are checkpoints.
float checkpointTime(float duration, int step)
{
    auto offset = step * 2 >= checkpoints ? 0.5f : 0.f;
    return duration * (static_cast<float>(step) + offset) / checkpoints;
}

bool isEmissiveCore(const Graphics::Image& image, int x, int y)
{
    return brightness(image.at(x, y)) > emissiveBrightness;
}

// Whether each pixel lies within haloReach pixels, along both axes, of a
// marked one: a box dilation, run as two passes of sums.
Vector<char> dilate(int width, int height, const Vector<char>& marked)
{
    auto alongRows = Vector<char>(width * height);
    auto result = Vector<char>(width * height);
    auto sums = Vector<int>(std::max(width, height) + 1);

    auto window = [&](int index, int size)
    {
        auto first = std::max(index - haloReach, 0);
        auto last = std::min(index + haloReach, size - 1);
        return sums[last + 1] - sums[first] > 0;
    };

    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
            sums[x + 1] = sums[x] + marked[y * width + x];

        for (int x = 0; x < width; ++x)
            alongRows[y * width + x] = window(x, width) ? 1 : 0;
    }

    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y)
            sums[y + 1] = sums[y] + alongRows[y * width + x];

        for (int y = 0; y < height; ++y)
            result[y * width + x] = window(y, height) ? 1 : 0;
    }

    return result;
}

// How turning bloom on changed a frame: how much it brightened near the
// brightest pixels of the frame without it (flames, the bulb, the orrery's
// sun, candle-lit surfaces) and away from them, in the dark away from them,
// and the most it took from any pixel. Bloom adds what is brighter than its
// threshold, blurred, so it lifts what is near bright pixels and never
// darkens; a frame it lifts everywhere has gone hazy. A pixel, not a
// channel: the ACES curve's output matrix may trade a little of one channel
// for another as light is added.
struct BloomEffect
{
    float emissive = 0.f;
    float nearRise = 0.f;
    float farRise = 0.f;
    float darkRise = 0.f;
    float meanRise = 0.f;
    float largestDrop = 0.f;

    bool hasEmissive() const { return emissive > minimumEmissive; }

    bool neverDarkens() const { return largestDrop <= bloomDarkenLimit; }

    bool isTasteful() const
    {
        return neverDarkens() && meanRise < hazeLimit && farRise < hazeLimit
               && darkRise < darkRiseLimit;
    }

    bool glowsAroundEmissives() const
    {
        return nearRise > minimumHalo && nearRise > haloContrast * farRise;
    }
};

BloomEffect measureBloom(const Graphics::Image& without, const Graphics::Image& with)
{
    auto effect = BloomEffect {};

    if (!sameSize(without, with))
        return effect;

    auto width = without.width();
    auto height = without.height();
    auto cores = Vector<char>(width * height);

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            cores[y * width + x] = isEmissiveCore(without, x, y) ? 1 : 0;

    auto near = dilate(width, height, cores);
    auto nearTotal = 0.0;
    auto farTotal = 0.0;
    auto total = 0.0;
    auto darkTotal = 0.0;
    auto nearCount = 0;
    auto farCount = 0;
    auto darkCount = 0;
    auto coreCount = 0;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            auto index = y * width + x;
            auto before = brightness(without.at(x, y));
            auto rise = brightness(with.at(x, y)) - before;
            total += rise;
            effect.largestDrop = std::max(effect.largestDrop, -rise);

            if (cores[index])
                ++coreCount;
            else if (near[index])
            {
                nearTotal += rise;
                ++nearCount;
            }
            else
            {
                farTotal += rise;
                ++farCount;

                if (before < darkBrightness)
                {
                    darkTotal += rise;
                    ++darkCount;
                }
            }
        }

    auto count = static_cast<float>(width * height);
    effect.emissive = static_cast<float>(coreCount) / count;
    effect.nearRise =
        nearCount > 0 ? static_cast<float>(nearTotal / nearCount) : 0.f;
    effect.farRise = farCount > 0 ? static_cast<float>(farTotal / farCount) : 0.f;
    effect.darkRise =
        darkCount > 0 ? static_cast<float>(darkTotal / darkCount) : 0.f;
    effect.meanRise = static_cast<float>(total) / count;
    return effect;
}

int framesToSettle(const RenderOptions& options)
{
    if (options.anyRayTracing())
        return tracedSettleFrames;

    if (options.temporalAntialiasing.enabled)
        return temporalSettleFrames;

    return 1;
}

// The frame as the app shows it: the history started afresh, then drawn
// until temporal antialiasing and the traced lighting's denoisers settle.
Graphics::Image settledFrame(WorkshopView& view)
{
    view.cut();
    auto image = Graphics::Image {};
    auto frames = framesToSettle(view.options);

    for (int frame = 0; frame < frames; ++frame)
        image = view.renderToImage(1.f);

    return image;
}

Graphics::Image settledFrame(WorkshopView& view, float time)
{
    view.showLoopAt(time);
    return settledFrame(view);
}
} // namespace

int runCheck(const std::optional<FilePath>& file,
             const std::optional<FilePath>& saveDirectory)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("ClockworkWorkshop --check: no GPU device");
        return 1;
    }

    if (EACPModels::Blocks::isWarpOnArm64())
    {
        Console::print("ClockworkWorkshop --check: skipped, WARP on ARM64 "
                       "crashes on its shaders");
        return skippedExitCode;
    }

    auto view = WorkshopView {file};
    view.setBounds(
        {0.f, 0.f, static_cast<float>(checkWidth), static_cast<float>(checkHeight)});

    if (!view.isLoaded())
    {
        Console::print(
            Strings::format("ClockworkWorkshop --check: {}", view.loadError()));
        Console::print("ClockworkWorkshop --check: FAIL");
        return 1;
    }

    const auto& model = view.workshop.getModel();
    const auto& lights = view.workshop.getGpuModel().lights;
    auto duration = view.loopDuration();

    Console::print(Strings::format(
        "ClockworkWorkshop --check: {}, {} node(s), {} light(s), loop {:.2f} s",
        view.sceneName,
        model.nodes.size(),
        lights.size(),
        duration));

    for (const auto& warning: model.warnings)
        Console::print(Strings::format("  warning: {}", warning));

    auto passed = true;
    auto expect = [&](bool condition, const std::string& line)
    {
        report(line, condition);
        passed = passed && condition;
    };

    expect(view.hasFlyThrough() && duration > 0.f,
           Strings::format("an animated camera and {} clip(s)",
                           view.workshop.clipCount()));
    expect(countLights(lights, LightType::Directional) == 1
               && countLights(lights, LightType::Spot) >= 1
               && countLights(lights, LightType::Point) >= 2,
           Strings::format("moonlight, {} spot and {} point light(s)",
                           countLights(lights, LightType::Spot),
                           countLights(lights, LightType::Point)));
    expect(!model.skins.empty() && hasMorphTargets(model),
           Strings::format("{} skin(s) and morph targets", model.skins.size()));

    auto transmissive = countMaterials(
        model,
        [](const Material& material) { return material.transmission.has_value(); });
    auto withVolume = countMaterials(
        model, [](const Material& material) { return material.volume.has_value(); });
    auto coated = countMaterials(model,
                                 [](const Material& material)
                                 { return material.clearcoat.has_value(); });
    expect(transmissive > 0 && withVolume > 0 && coated > 0,
           Strings::format(
               "{} transmissive, {} with volume, {} clearcoated material(s)",
               transmissive,
               withVolume,
               coated));

    if (!view.hasFlyThrough())
    {
        Console::print("ClockworkWorkshop --check: FAIL");
        return 1;
    }

    auto previous = Graphics::Image {};
    auto framesWithHalo = 0;

    for (int step = 0; step < checkpoints; ++step)
    {
        auto time = checkpointTime(duration, step);
        auto image = settledFrame(view, time);
        auto exposure = measureExposure(image);
        auto spread = image.isValid() ? brightnessSpread(image) : 0.f;
        auto moved =
            step == 0 ? 1.f : changedFraction(previous, image, changeTolerance);
        saveFrame(image, saveDirectory, Strings::format("t{:04.1f}", time));

        expect(image.isValid() && spread > 0.04f && exposure.mean > 0.03f
                   && exposure.mean < 0.6f && exposure.blownOut < 0.03f
                   && moved > 0.05f,
               Strings::format("t={:5.2f}: mean {:.3f} blown {:.2f}% moved {:.0f}%",
                               time,
                               exposure.mean,
                               exposure.blownOut * 100.f,
                               moved * 100.f));
        previous = image;

        if (view.options.anyRayTracing())
            expect(view.renderer.tracedLighting().result() != nullptr,
                   "  reflections, shadows and occlusion were ray traced");

        view.options.bloom.enabled = false;
        auto withoutBloom = settledFrame(view);
        view.options.bloom.enabled = true;
        saveFrame(
            withoutBloom, saveDirectory, Strings::format("t{:04.1f}-nobloom", time));

        auto bloom = measureBloom(withoutBloom, image);
        framesWithHalo +=
            bloom.hasEmissive() && bloom.glowsAroundEmissives() ? 1 : 0;
        expect(bloom.isTasteful(),
               Strings::format("  bloom: +{:.3f} near, +{:.4f} away, +{:.4f} dark, "
                               "+{:.4f} mean, -{:.4f} at most",
                               bloom.nearRise,
                               bloom.farRise,
                               bloom.darkRise,
                               bloom.meanRise,
                               bloom.largestDrop));
    }

    expect(framesWithHalo >= checkpoints / 2,
           Strings::format("bloom haloes the brightest pixels in {} of {} frames",
                           framesWithHalo,
                           checkpoints));

    auto first = settledFrame(view, 0.f);
    auto last = settledFrame(view, duration - 0.001f);
    auto seam = changedFraction(first, last, changeTolerance);
    expect(seam < 0.01f,
           Strings::format("the loop's end matches its start: {:.2f}% differ",
                           seam * 100.f));

    auto stillTime = duration / checkpoints;
    view.showLoopAt(stillTime);
    view.camera.takeOver(view.workshop.getModel(), view.workshop.nodeWorlds());
    auto before = settledFrame(view);
    view.showLoopAt(stillTime + 1.f);
    auto after = settledFrame(view);
    auto drewShadowMaps = view.renderer.shadowFrame().hasMaps();
    auto animated = changedFraction(before, after, changeTolerance);
    saveFrame(after, saveDirectory, "still-camera");
    expect(animated > 0.003f,
           Strings::format("under a still camera {:.2f}% of the frame moves in 1 s",
                           animated * 100.f));

    auto temporal = view.options.temporalAntialiasing.enabled;
    view.options.temporalAntialiasing.enabled = false;
    auto shadowed = settledFrame(view);
    auto tracedShadows = view.options.rtShadows;
    view.options.shadows.enabled = false;
    view.options.rtShadows = false;
    auto unshadowed = settledFrame(view);
    view.options.shadows.enabled = true;
    view.options.rtShadows = tracedShadows;
    view.options.temporalAntialiasing.enabled = temporal;
    auto change = brightnessChange(unshadowed, shadowed, darkenThreshold);
    saveFrame(unshadowed, saveDirectory, "still-camera-noshadows");
    expect(drewShadowMaps && change.darkened > 0.01f
               && change.largestBrightening < 0.05f,
           Strings::format("shadows darken {:.1f}%, brighten at most {:.3f}",
                           change.darkened * 100.f,
                           change.largestBrightening));

    Console::print(
        Strings::format("ClockworkWorkshop --check: {}", passed ? "PASS" : "FAIL"));
    return passed ? 0 : 1;
}

int runBenchmark(const std::optional<FilePath>& file)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("ClockworkWorkshop --bench: no GPU device");
        return 1;
    }

    auto view = WorkshopView {file};
    view.setBounds(
        {0.f, 0.f, static_cast<float>(checkWidth), static_cast<float>(checkHeight)});

    if (!view.isLoaded())
    {
        Console::print(
            Strings::format("ClockworkWorkshop --bench: {}", view.loadError()));
        return 1;
    }

    auto milliseconds = Time::millisecondsPerRun(
        2, 10, [&] { std::ignore = view.renderToImage(1.f); });
    Console::print(Strings::format(
        "ClockworkWorkshop --bench: {}x{} off-screen frame with read-back: "
        "{:.2f} ms ({:.0f} fps)",
        checkWidth,
        checkHeight,
        milliseconds,
        milliseconds > 0.0 ? 1000.0 / milliseconds : 0.0));
    return 0;
}
} // namespace ClockworkWorkshopDemo
