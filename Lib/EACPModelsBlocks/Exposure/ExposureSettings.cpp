#include "ExposureSettings.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
float clampedLuminance(float luminance, const AutoExposureSettings& settings)
{
    auto low = std::max(settings.minLuminance, 1e-6f);
    auto high = std::max(settings.maxLuminance, low);
    return std::clamp(luminance, low, high);
}
} // namespace

float getExposureForLuminance(float averageLuminance,
                              const AutoExposureSettings& settings)
{
    return std::max(settings.key, 0.f)
           / clampedLuminance(averageLuminance, settings);
}

float getAdaptationShare(float speed, float deltaSeconds)
{
    return 1.f - std::exp(-std::max(speed, 0.f) * std::max(deltaSeconds, 0.f));
}

float adaptLuminance(float adapted,
                     float measured,
                     const AutoExposureSettings& settings)
{
    auto from = std::log2(clampedLuminance(adapted, settings));
    auto to = std::log2(clampedLuminance(measured, settings));
    auto speed = to > from ? settings.brighteningSpeed : settings.darkeningSpeed;
    auto share = getAdaptationShare(speed, settings.deltaSeconds);
    return std::exp2(from + (to - from) * share);
}
} // namespace EACPModels::Blocks
