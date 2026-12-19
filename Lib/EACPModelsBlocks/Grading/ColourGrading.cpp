#include "ColourGrading.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
float gradeChannel(float value,
                   float luma,
                   float lift,
                   float gamma,
                   float gain,
                   const ColourGradingSettings& settings)
{
    auto saturated =
        std::clamp((value - luma) * settings.saturation + luma, 0.f, 1.f);
    auto lifted = saturated + lift * (1.f - saturated);
    auto gained = std::max(lifted * gain, 0.f);
    return std::clamp(std::pow(gained, 1.f / std::max(gamma, 1e-4f)), 0.f, 1.f);
}
} // namespace

Vec3 gradeColour(const Vec3& colour, const ColourGradingSettings& settings)
{
    if (!settings.enabled)
        return colour;

    auto contrast = [&](float value)
    { return (value - 0.5f) * settings.contrast + 0.5f; };
    auto contrasted =
        Vec3 {contrast(colour.x), contrast(colour.y), contrast(colour.z)};
    auto luma =
        contrasted.x * 0.2126f + contrasted.y * 0.7152f + contrasted.z * 0.0722f;

    return {gradeChannel(contrasted.x,
                         luma,
                         settings.lift.x,
                         settings.gamma.x,
                         settings.gain.x,
                         settings),
            gradeChannel(contrasted.y,
                         luma,
                         settings.lift.y,
                         settings.gamma.y,
                         settings.gain.y,
                         settings),
            gradeChannel(contrasted.z,
                         luma,
                         settings.lift.z,
                         settings.gamma.z,
                         settings.gain.z,
                         settings)};
}
} // namespace EACPModels::Blocks
