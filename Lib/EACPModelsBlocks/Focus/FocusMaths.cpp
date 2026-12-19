#include "FocusMaths.h"

#include <algorithm>

namespace EACPModels::Blocks
{
float circleOfConfusionScale(const DepthOfFieldSettings& settings, int imageHeight)
{
    auto focal = std::max(settings.focalLength, 1e-4f);
    auto focus = std::max(settings.focusDistance, focal * 1.001f);
    auto aperture = focal / std::max(settings.fNumber, 0.1f);
    auto onSensor = 0.5f * aperture * focal / (focus - focal);
    return onSensor * static_cast<float>(imageHeight)
           / std::max(settings.sensorHeight, 1e-4f);
}

float circleOfConfusion(float depth,
                        float scale,
                        const DepthOfFieldSettings& settings)
{
    auto limit = std::max(settings.maxRadiusPixels, 0.f);
    auto radius = scale * (1.f - settings.focusDistance / std::max(depth, 1e-4f));
    return std::clamp(radius, -limit, limit);
}

GPU::Float circleOfConfusion(const GPU::Float& depth,
                             const GPU::Float& scale,
                             const GPU::Float& focusDistance,
                             const GPU::Float& maxRadius)
{
    using namespace eacp::GPU;

    auto radius = scale * (1.f - focusDistance / max(depth, 1e-4f));
    return clamp(radius, -maxRadius, maxRadius);
}
} // namespace EACPModels::Blocks
