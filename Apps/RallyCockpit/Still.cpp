#include "Still.h"

#include "CockpitView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Strings.h>

namespace RallyCockpitDemo
{
namespace
{
constexpr auto frameDelta = 1.0 / 60.0;

int failStill(const std::string& reason)
{
    Console::print(Strings::format("RallyCockpit --still: {}", reason));
    return 1;
}
} // namespace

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

int renderStill(const StillSettings& settings)
{
    if (!GPU::Device::shared().isValid())
        return failStill("no GPU device");

    auto view = CockpitView {settings.scene};
    view.setBounds({0.f,
                    0.f,
                    static_cast<float>(settings.width),
                    static_cast<float>(settings.height)});

    auto image = Graphics::Image {};
    auto time = Threads::FrameTime {};

    for (int frame = 0; frame < settings.frames; ++frame)
    {
        time.time += frameDelta;
        time.delta = frameDelta;
        view.update(time);
        image = view.renderToImage(1.f);
    }

    if (!image.isValid())
        return failStill("the frame did not read back");

    image.save(settings.output);
    Console::print(Strings::format("RallyCockpit --still: {} ({}x{}, {} frames)",
                                   settings.output.str(),
                                   settings.width,
                                   settings.height,
                                   settings.frames));
    return 0;
}
} // namespace RallyCockpitDemo
