#pragma once

#include "../Common.h"

// The knobs and arithmetic of auto-exposure, which need no GPU: the scene's
// average luminance is measured as the mean of its log2 (so a few very bright
// pixels cannot dominate it), eased towards over time as an eye adapts, and
// the exposure is the one that puts that average at the key value.
// AutoExposure measures and adapts on the GPU; these are the CPU reference.
namespace EACPModels::Blocks
{
struct AutoExposureSettings final
{
    bool operator==(const AutoExposureSettings&) const = default;

    // Off measures nothing and keeps no targets; the exposure is the manual one.
    bool enabled = false;

    // Where the adapted average lands after exposure: 0.18, middle grey.
    float key = 0.18f;

    // The luminance range a pixel's is clamped to before it is averaged, and
    // so the range the exposure follows: below the minimum the scene is left
    // dark, above the maximum it is left bright.
    float minLuminance = 0.002f;
    float maxLuminance = 64.f;

    // How fast the adaptation closes the gap each second (the gap shrinks by
    // e^-speed a second), when the scene gets brighter and when it gets
    // darker: eyes adapt to light faster than to the dark.
    float brighteningSpeed = 3.f;
    float darkeningSpeed = 1.f;

    // The time since the last frame, in seconds.
    float deltaSeconds = 1.f / 60.f;
};

// key / luminance, the luminance clamped to the settings' range first.
float getExposureForLuminance(float averageLuminance,
                              const AutoExposureSettings& settings);

// One frame's adaptation from adapted towards measured, in log2 luminance:
// the share 1 - e^(-speed * deltaSeconds) of the gap is closed, speed being
// the brightening or the darkening one. Both are clamped to the range first.
float adaptLuminance(float adapted,
                     float measured,
                     const AutoExposureSettings& settings);

// The share of the gap one frame closes, as adaptLuminance takes it.
float getAdaptationShare(float speed, float deltaSeconds);
} // namespace EACPModels::Blocks
