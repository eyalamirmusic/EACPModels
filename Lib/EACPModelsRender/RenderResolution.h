#pragma once

#include "Bench/FrameBench.h"
#include "DeviceQuality.h"
#include "Renderer.h"

#include <EACPModelsBlocks/Quality/ResolutionSetting.h>

namespace EACPModels::Render
{
using Blocks::RenderResolutionChoice;
using Blocks::renderResolutionChoices;

// The blocks' ResolutionSetting for a view that draws with Renderer: it calls
// apply() before each render, U cycles it, and eacp-models-ui's
// SettingsOverlay shows it.
class RenderResolution : public Blocks::ResolutionSetting
{
public:
    // Auto, within renderPixelBudgetFor(quality).
    explicit RenderResolution(DeviceQuality quality = qualityForThisDevice());
    explicit RenderResolution(double pixelBudgetToUse);

    // Holds the scale a bench run asks for, Auto where it asks for none.
    void applyBenchSettings(const BenchSettings& settings);

    // Sets options.renderScale for a frame of outputPixels.
    void apply(RenderOptions& options, Graphics::Point outputPixels);
};
} // namespace EACPModels::Render
