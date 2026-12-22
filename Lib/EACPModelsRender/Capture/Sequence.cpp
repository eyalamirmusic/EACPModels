#include "Sequence.h"

#include "FixedStepClock.h"
#include "Still.h"

#include <eacp/Core/Platform/ScopedAutoReleasePool.h>
#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Time.h>

#include <atomic>
#include <cmath>
#include <exception>

namespace EACPModels::Render
{
namespace Console = eacp::Console;
namespace Strings = eacp::Strings;
namespace Threads = eacp::Threads;

namespace
{
constexpr auto framesPerReport = 300;

// Compresses frames on the thread pool, a batch in memory at a time.
class FrameWriter
{
public:
    explicit FrameWriter(const eacp::FilePath& directoryToUse)
        : directory(directoryToUse)
    {
    }

    void write(const eacp::Graphics::Image& image, int number)
    {
        auto path = directory / sequenceFrameName(number);
        tasks.submit([this, image, path] { writeFrame(image, path); });

        if (++pending < batch)
            return;

        finish();
    }

    void finish()
    {
        tasks.wait();
        pending = 0;
    }

    bool hasFailed() const { return failed; }

private:
    void writeFrame(const eacp::Graphics::Image& image, const eacp::FilePath& path)
    {
        try
        {
            auto png = image.toPng();
            eacp::Files::writeFileAtomically(path, png);
        }
        catch (const std::exception& error)
        {
            failed = true;
            Console::print(Strings::format("{}: {}", path.str(), error.what()));
        }
    }

    static constexpr auto batch = 16;

    eacp::FilePath directory;
    std::atomic<bool> failed {false};
    int pending = 0;
    Threads::TaskGroup tasks;
};

int failSequence(const std::string& appName, const std::string& reason)
{
    Console::print(Strings::format("{} --sequence: {}", appName, reason));
    return 1;
}

eacp::Graphics::Image drawAt(eacp::GPU::GPUView& view, Threads::FrameTime time)
{
    view.update(time);
    return view.renderToImage(1.f);
}
} // namespace

int SequenceSettings::frameCount() const
{
    auto seconds = to.value_or(from) - from;
    return static_cast<int>(std::lround(seconds * framesPerSecond));
}

void addSequenceOptions(eacp::Args::Parser& cli, SequenceSettings& settings)
{
    cli.option("--sequence",
               settings.directory,
               "render the animation off-screen into numbered PNGs in this "
               "directory, at --size, a fixed step apart, and exit");
    cli.option("--fps", settings.framesPerSecond, "the --sequence's frame rate (60)")
        .atLeast(1.f);
    cli.option("--from", settings.from, "seconds the --sequence starts at (0)");
    cli.option("--to",
               settings.to,
               "seconds the --sequence ends at (the animation's full length)");
    cli.option("--settle",
               settings.settleFrames,
               "frames held at --from before the --sequence's first (240)")
        .atLeast(0);
}

std::string sequenceFrameName(int number)
{
    return Strings::format("frame_{:06}.png", number);
}

int renderSequence(eacp::GPU::GPUView& view,
                   const SequenceSettings& settings,
                   const std::string& appName)
{
    if (!eacp::GPU::Device::shared().isValid())
        return failSequence(appName, "no GPU device");

    auto count = settings.frameCount();

    if (count <= 0)
        return failSequence(appName, "--to must be after --from");

    if (!eacp::Files::createDirectories(settings.directory))
        return failSequence(appName, "cannot make " + settings.directory.str());

    prepareOffscreen(view, settings.width, settings.height);

    auto clock = FixedStepClock {settings.framesPerSecond};

    for (int frame = 0; frame < settings.settleFrames; ++frame)
    {
        auto pool = eacp::ScopedAutoReleasePool {};
        drawAt(view, clock.held());
    }

    auto writer = FrameWriter {settings.directory};
    auto taken = eacp::Time::Stopwatch {};

    for (int number = 1; number <= count; ++number)
    {
        auto pool = eacp::ScopedAutoReleasePool {};
        auto image = drawAt(view, number == 1 ? clock.held() : clock.advance());

        if (!image.isValid())
            return failSequence(
                appName, Strings::format("frame {} did not read back", number));

        writer.write(image, number);

        if (writer.hasFailed())
            return failSequence(appName, "a frame could not be written");

        if (number % framesPerReport == 0)
            Console::print(
                Strings::format("{} --sequence: {}/{} frames, {:.1f} ms each",
                                appName,
                                number,
                                count,
                                taken.elapsedMilliseconds() / number));
    }

    writer.finish();

    if (writer.hasFailed())
        return failSequence(appName, "a frame could not be written");

    Console::print(Strings::format("{} --sequence: {} ({}x{}, {} frames at {} fps)",
                                   appName,
                                   settings.directory.str(),
                                   settings.width,
                                   settings.height,
                                   count,
                                   settings.framesPerSecond));
    return 0;
}
} // namespace EACPModels::Render
