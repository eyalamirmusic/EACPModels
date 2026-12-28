#include "Tools.h"

#include "TempleView.h"

#include <eacp/Core/Maths/Constants.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>
#include <eacp/Core/Utils/Time.h>

#include <ctime>
#include <map>

namespace SunkenTempleDemo
{
namespace
{
constexpr auto frameDelta = 1.0 / 60.0;

int fail(const std::string& reason)
{
    Console::print(Strings::format("SunkenTemple: {}", reason));
    return 1;
}

DeviceQuality qualityFor(const HeadlessSettings& settings)
{
    return settings.reduced ? DeviceQuality::Reduced : qualityForThisDevice();
}

Graphics::Image drawNextFrame(TempleView& view, Threads::FrameTime& time)
{
    time.time += frameDelta;
    time.delta = frameDelta;
    view.update(time);
    return view.renderToImage(1.f);
}

void prepareOffscreen(TempleView& view, const HeadlessSettings& settings)
{
    removeSubviews(view);
    view.setBounds({0.f,
                    0.f,
                    static_cast<float>(settings.width),
                    static_cast<float>(settings.height)});
}

// A second's drag from the left to the right, ending with the last frame.
void dragAcross(TempleView& view, const HeadlessSettings& settings, int frame)
{
    constexpr auto dragFrames = 60;
    constexpr auto heightShare = 0.82f;
    auto step = frame - (settings.frames - dragFrames);

    if (step < 0)
        return;

    auto share = 0.33f + 0.33f * static_cast<float>(step) / dragFrames;
    auto event = Graphics::MouseEvent {};
    event.pos = {share * static_cast<float>(settings.width),
                 heightShare * static_cast<float>(settings.height)};

    if (step == 0)
        return view.mouseDown(event);

    event.type = Graphics::MouseEventType::Dragged;
    view.mouseDragged(event);
}

// Directions spread evenly over the sphere.
Vec3 spreadDirection(int index, int count)
{
    constexpr auto goldenAngle = 2.3999632f;
    auto y =
        1.f - 2.f * (static_cast<float>(index) + 0.5f) / static_cast<float>(count);
    auto radius = std::sqrt(std::max(1.f - y * y, 0.f));
    auto angle = goldenAngle * static_cast<float>(index);
    return {radius * std::cos(angle), y, radius * std::sin(angle)};
}
} // namespace

bool HeadlessSettings::setSize(const std::string& size)
{
    auto parts = Strings::split(size, 'x');

    if (parts.size() != 2)
        return false;

    width = Strings::tryParse<int>(parts[0]).value_or(0);
    height = Strings::tryParse<int>(parts[1]).value_or(0);
    return width > 0 && height > 0;
}

int renderStill(const HeadlessSettings& settings)
{
    if (!GPU::Device::shared().isValid())
        return fail("no GPU device");

    auto view = TempleView {qualityFor(settings), settings.drawing};

    if (!view.loading.finishNow() || !view.isLoaded())
        return fail("the temple did not load");

    view.drawRepeatably(settings.reduced ? SkyBuilding::InParts
                                         : SkyBuilding::AtOnce);
    prepareOffscreen(view, settings);

    if (settings.hour >= 0.f)
        view.hourOffset = settings.hour - settings.seconds;

    view.jumpTo(settings.seconds - static_cast<float>(settings.frames * frameDelta));

    if (settings.fromOrbit)
        view.showCourtyard();

    auto image = Graphics::Image {};
    auto time = Threads::FrameTime {};

    for (int frame = 0; frame < settings.frames; ++frame)
    {
        if (settings.stir)
            dragAcross(view, settings, frame);

        image = drawNextFrame(view, time);

        if (auto number = frame - settings.frames + settings.sequence;
            number >= 0 && image.isValid())
            image.save(
                settings.still.parentDirectory()
                / Strings::format("{}-{:03}.png", settings.still.stem(), number));
    }

    if (!image.isValid())
        return fail("the frame did not read back");

    image.save(settings.still);
    Console::print(Strings::format("SunkenTemple --still: {} at {:.1f} s",
                                   settings.still.str(),
                                   view.getLoopTime()));
    return 0;
}

int runBenchmark(const HeadlessSettings& settings)
{
    // At 13 seconds the waterline stands on the lens, at 16 it is under it.
    constexpr auto moments =
        Array<float, 7> {3.f, 13.f, 16.f, 22.f, 31.f, 40.f, 48.f};
    constexpr auto warmUpFrames = 40;
    auto& device = GPU::Device::shared();

    if (!device.isValid())
        return fail("no GPU device");

    auto view = TempleView {qualityFor(settings), settings.drawing};

    if (!view.loading.finishNow())
        return fail("the temple did not load");

    prepareOffscreen(view, settings);
    auto time = Threads::FrameTime {};

    for (auto moment: moments)
    {
        view.jumpTo(moment);

        for (int frame = 0; frame < warmUpFrames; ++frame)
            drawNextFrame(view, time);

        auto passes = std::map<std::string, double> {};
        auto gpuMilliseconds = 0.0;
        auto updateMilliseconds = 0.0;
        auto worstUpdate = 0.0;
        auto worstGpu = 0.0;
        auto processorBefore = std::clock();
        auto timed = 0;
        auto lastRead = std::uint64_t {0};
        auto watch = Time::Stopwatch {};

        for (int frame = 0; frame < settings.frames; ++frame)
        {
            auto updating = Time::Stopwatch {};
            time.time += frameDelta;
            view.update(time);
            auto taken = updating.elapsedMilliseconds();
            updateMilliseconds += taken;
            worstUpdate = std::max(worstUpdate, taken);
            std::ignore = view.renderToImage(1.f);

            const auto& timings = device.lastFrameTimings();

            if (timings.frameIndex == 0 || timings.frameIndex == lastRead)
                continue;

            lastRead = timings.frameIndex;
            gpuMilliseconds += timings.milliseconds;
            worstGpu = std::max(worstGpu, static_cast<double>(timings.milliseconds));
            ++timed;

            for (const auto& pass: timings.passes)
                passes[pass.label] += pass.milliseconds;
        }

        auto wall = watch.elapsedMilliseconds() / settings.frames;
        auto processor = 1000.0 * static_cast<double>(std::clock() - processorBefore)
                         / CLOCKS_PER_SEC / settings.frames;
        auto samples = std::max(timed, 1);
        Console::print(Strings::format(
            "{:4.0f} s, {}x{}: GPU {:.2f} ms (worst {:.2f}), update {:.2f} ms "
            "(worst {:.2f}), with read-back {:.2f} ms, {:.2f} of it on the CPU",
            moment,
            settings.width,
            settings.height,
            gpuMilliseconds / samples,
            worstGpu,
            updateMilliseconds / settings.frames,
            worstUpdate,
            wall,
            processor));

        for (const auto& [label, milliseconds]: passes)
            if (milliseconds / samples > 0.2)
                Console::print(Strings::format(
                    "       {:<28} {:.2f} ms", label, milliseconds / samples));
    }

    return 0;
}

int checkFlight()
{
    constexpr auto samples = 1200;
    constexpr auto directions = 160;
    constexpr auto reach = 1.f;
    constexpr auto allowed = 0.35f;

    auto result = importBundledGltf(templeAsset());

    if (!result.model)
        return fail(result.error);

    auto solids = SolidScene {*result.model};
    auto passed = true;
    auto closest = reach;
    auto previous = flightCameraAt(0.f).eye;

    for (int sample = 1; sample <= samples; ++sample)
    {
        auto seconds = loopSeconds * static_cast<float>(sample) / samples;
        auto eye = flightCameraAt(seconds).eye;
        auto step = eye - previous;
        auto distance = length(step);
        auto clearance = reach;

        for (int i = 0; i < directions; ++i)
            if (auto near = solids.firstHit({eye, spreadDirection(i, directions)},
                                            clearance))
                clearance = *near;

        closest = std::min(closest, clearance);

        if (distance > 0.f
            && solids.firstHit({previous, step * (1.f / distance)}, distance))
        {
            passed = false;
            Console::print(Strings::format("{:.2f} s passes through", seconds));
        }

        if (sample % 20 == 0 || clearance < allowed)
            Console::print(Strings::format(
                "{:5.2f} s  ({:6.2f} {:6.2f} {:6.2f})  clear {:.2f}  speed {:.2f}",
                seconds,
                eye.x,
                eye.y,
                eye.z,
                clearance,
                distance * samples / loopSeconds));

        previous = eye;
    }

    passed = passed && closest >= allowed;
    Console::print(Strings::format("closest {:.2f}, {} triangles: {}",
                                   closest,
                                   solids.getNumTriangles(),
                                   passed ? "clear" : "TOO CLOSE"));
    return passed ? 0 : 1;
}
} // namespace SunkenTempleDemo
