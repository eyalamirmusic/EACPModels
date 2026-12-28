#pragma once

#include "Overlay.h"

#include <EACPModelsRender/Capture/Still.h>

#include <eacp/Core/App/Args.h>

#include <optional>
#include <string>

namespace EACPModels::Controls
{
// What a demo's command line asks of an off-screen picture of its view.
struct CaptureOptions
{
    bool isWanted() const { return !still.output.empty(); }

    Render::StillSettings still;
    std::string size {"1280x720"};
    std::optional<float> renderScale;
    bool settingsOpen = false;
};

// --still, --frames, --size, --render-scale and --settings-open.
void addCaptureOptions(eacp::Args::Parser& cli, CaptureOptions& capture);

int renderLoadedCapture(eacp::GPU::GPUView& view,
                        SettingsOverlay& settings,
                        Blocks::ResolutionSetting& resolution,
                        const CaptureOptions& capture,
                        const std::string& appName);

// Render::renderStill at the render scale asked for, with the settings panel
// open in the picture where that was asked for too, once the view's
// LoadingScreen, its loading member, has loaded the scene. Returns the exit
// code: 1 where it did not load.
template <typename View>
int renderCapture(View& view,
                  SettingsOverlay& settings,
                  Blocks::ResolutionSetting& resolution,
                  const CaptureOptions& capture,
                  const std::string& appName)
{
    if (!view.loading.finishNow())
        return 1;

    return renderLoadedCapture(view, settings, resolution, capture, appName);
}
} // namespace EACPModels::Controls
