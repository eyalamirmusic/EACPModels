#include "RenderResolution.h"

namespace EACPModels::Render
{
RenderResolution::RenderResolution(DeviceQuality quality)
    : RenderResolution(renderPixelBudgetFor(quality))
{
}

RenderResolution::RenderResolution(double pixelBudgetToUse)
    : ResolutionSetting(pixelBudgetToUse)
{
}

void RenderResolution::applyBenchSettings(const BenchSettings& settings)
{
    setFixedScale(fixedRenderScaleOf(settings));
}

void RenderResolution::apply(RenderOptions& options, Graphics::Point outputPixels)
{
    options.renderScale = update(outputPixels);
}
} // namespace EACPModels::Render
