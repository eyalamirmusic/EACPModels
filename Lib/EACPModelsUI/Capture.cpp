#include "Capture.h"

#include <eacp/Core/Utils/Console.h>

namespace EACPModels::Controls
{
void addCaptureOptions(eacp::Args::Parser& cli, CaptureOptions& capture)
{
    cli.option("--still",
               capture.still.output,
               "render off-screen with the app's settings, write this PNG and "
               "exit without opening a window");
    cli.option(
           "--frames", capture.still.frames, "frames to advance for --still (60)")
        .atLeast(1);
    cli.option("--size", capture.size, "the --still size as WxH (1280x720)");
    cli.option("--render-scale",
               capture.renderScale,
               "the --still's render scale, as 0.5, upscaled to its size");
    cli.flag("--settings-open",
             capture.settingsOpen,
             "draw the settings panel, open, into the --still");
}

int renderLoadedCapture(eacp::GPU::GPUView& view,
                        SettingsOverlay& settings,
                        Blocks::ResolutionSetting& resolution,
                        const CaptureOptions& capture,
                        const std::string& appName)
{
    auto still = Render::withSize(capture.still, capture.size);

    if (!still)
    {
        eacp::Console::print(appName + ": --size wants WxH, as 1280x720");
        return 2;
    }

    still->withControls = capture.settingsOpen;
    settings.setOpen(capture.settingsOpen);

    if (capture.renderScale)
        resolution.setFixedScale(capture.renderScale);

    return Render::renderStill(view, *still, appName);
}
} // namespace EACPModels::Controls
