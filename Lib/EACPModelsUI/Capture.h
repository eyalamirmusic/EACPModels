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

// Render::renderStill at the render scale asked for, with the settings panel
// open in the picture where that was asked for too. Returns the exit code.
int renderCapture(eacp::GPU::GPUView& view,
                  SettingsOverlay& settings,
                  Blocks::ResolutionSetting& resolution,
                  const CaptureOptions& capture,
                  const std::string& appName);
} // namespace EACPModels::Controls
