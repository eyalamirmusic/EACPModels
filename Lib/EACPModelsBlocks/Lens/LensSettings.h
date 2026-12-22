#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// A star of streaks around very bright sources, read from Bloom's bright pass
// and drawn into its chain, so it needs bloom on with at least two levels.
struct LensStreakSettings final
{
    bool operator==(const LensStreakSettings&) const = default;

    // How bright each arm is beside the bloom, whose own intensity scales it
    // too; 0 draws nothing.
    float intensity = 0.f;

    // 2 for one line through the source, 4 or 6 for a star.
    int points = 6;

    // How far an arm reaches, as a share of the image's height.
    float length = 0.12f;

    // Radians the star is turned by; at 0 one line is horizontal.
    float rotation = 0.f;

    // What the bright pass must exceed to streak, in linear HDR over the
    // bloom's own threshold.
    float threshold = 0.f;
};

// The finish a camera's lens and film leave on an image. Every amount is off
// at 0, and enabled turns them all off together.
struct LensSettings final
{
    bool operator==(const LensSettings&) const = default;

    bool enabled = false;

    // Natural falloff, cos^4 of the angle off the lens's axis: the tangent of
    // that angle at the corners, so 0.5 leaves them 64% of the light. At
    // roundness 1 it falls in circles, at 0 it follows the frame's shape;
    // the corners are as dark either way.
    float vignette = 0.f;
    float vignetteRoundness = 1.f;

    // How far red and blue part from green at the corners, as a share of the
    // image's height: 0.002 is about two pixels at 1080. It grows with the
    // square of the distance from the centre, where there is none.
    float chromaticAberration = 0.f;

    // Barrel distortion: how much the centre is enlarged beside the corners,
    // which stay where they are.
    float distortion = 0.f;

    // The largest change grain makes to a display colour, in the mid-tones,
    // fading to none at black and white; and its size in pixels.
    float grain = 0.f;
    float grainSize = 1.5f;

    LensStreakSettings streaks;
};
} // namespace EACPModels::Blocks
