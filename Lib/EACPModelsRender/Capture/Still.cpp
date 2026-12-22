#include "Still.h"

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>
#include <eacp/Core/Utils/Time.h>

namespace EACPModels::Render
{
namespace Console = eacp::Console;
namespace Strings = eacp::Strings;

namespace
{
constexpr auto frameDelta = 1.0 / 60.0;

int failStill(const std::string& appName, const std::string& reason)
{
    Console::print(Strings::format("{} --still: {}", appName, reason));
    return 1;
}

void setPixelBounds(GPU::GPUView& view, int width, int height)
{
    view.setBounds(
        {0.f, 0.f, static_cast<float>(width), static_cast<float>(height)});
}

// Controls follow what a frame changed once it is over, on the event loop,
// where a continuous view would also advance itself in real time.
void letControlsCatchUp(GPU::GPUView& view)
{
    view.setContinuous(false);
    eacp::Threads::runEventLoopFor(eacp::Time::MS {1});
}
} // namespace

float StillSettings::seconds() const
{
    return static_cast<float>(frames * frameDelta);
}

std::optional<StillSettings> withSize(StillSettings settings,
                                      const std::string& size)
{
    auto parts = Strings::split(size, 'x');

    if (parts.size() != 2)
        return std::nullopt;

    auto width = Strings::tryParse<int>(parts[0]);
    auto height = Strings::tryParse<int>(parts[1]);

    if (!width || !height || *width <= 0 || *height <= 0)
        return std::nullopt;

    settings.width = *width;
    settings.height = *height;
    return settings;
}

void removeSubviews(GPU::GPUView& view)
{
    auto subviews = view.getSubviews();

    for (auto* subview: subviews)
        view.removeSubview(*subview);
}

void prepareOffscreen(GPU::GPUView& view, int width, int height)
{
    setPixelBounds(view, width, height);
    removeSubviews(view);
}

int renderStill(GPU::GPUView& view,
                const StillSettings& settings,
                const std::string& appName)
{
    if (!GPU::Device::shared().isValid())
        return failStill(appName, "no GPU device");

    if (settings.withControls)
        setPixelBounds(view, settings.width, settings.height);
    else
        prepareOffscreen(view, settings.width, settings.height);

    auto image = eacp::Graphics::Image {};
    auto time = eacp::Threads::FrameTime {};
    auto frameTimes = eacp::Time::Samples {};

    for (int frame = 0; frame < settings.frames; ++frame)
    {
        if (settings.withControls)
            letControlsCatchUp(view);

        auto taken = eacp::Time::Stopwatch {};
        time.time += frameDelta;
        time.delta = frameDelta;
        view.update(time);
        image = view.renderToImage(1.f);
        frameTimes.add(taken.elapsedMilliseconds());
    }

    if (!image.isValid())
        return failStill(appName, "the frame did not read back");

    image.save(settings.output);
    Console::print(Strings::format(
        "{} --still: {} ({}x{}, {} frames, median {:.1f} ms each read back)",
        appName,
        settings.output.str(),
        settings.width,
        settings.height,
        settings.frames,
        frameTimes.median()));
    return 0;
}
} // namespace EACPModels::Render
