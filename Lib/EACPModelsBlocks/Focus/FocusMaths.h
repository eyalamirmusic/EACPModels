#pragma once

#include "../Common.h"

// A thin lens's circle of confusion: how wide a point at some distance is
// spread on the image, for a lens of a focal length and f-number focused at a
// distance. On the CPU and in a shader, the same arithmetic.
namespace EACPModels::Blocks
{
struct DepthOfFieldSettings
{
    bool enabled = false;

    // Where the lens is focused, in world units along the view.
    float focusDistance = 4.f;

    // The lens, in metres: 50 mm at f/2.8 on a full-frame sensor's 24 mm
    // height by default.
    float focalLength = 0.05f;
    float fNumber = 2.8f;
    float sensorHeight = 0.024f;

    // The widest blur, as a radius in pixels; also how far the gather reaches.
    float maxRadiusPixels = 12.f;
};

// The blur radius in pixels per unit of (1 - focus / depth), for an image
// imageHeight pixels tall: half the aperture (focal length / f-number) times
// focal length / (focus - focal length), scaled from the sensor to pixels.
float circleOfConfusionScale(const DepthOfFieldSettings& settings, int imageHeight);

// The signed blur radius in pixels of a point at view depth `depth`: negative
// in front of the focus, positive behind it, zero on it, clamped to
// maxRadiusPixels either way.
float circleOfConfusion(float depth,
                        float scale,
                        const DepthOfFieldSettings& settings);

GPU::Float circleOfConfusion(const GPU::Float& depth,
                             const GPU::Float& scale,
                             const GPU::Float& focusDistance,
                             const GPU::Float& maxRadius);
} // namespace EACPModels::Blocks
