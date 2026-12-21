#pragma once

#include "../Common.h"

// The arithmetic of a reconstruction-filter motion blur (after McGuire et
// al.'s): a G-buffer's motion turned into the streak a shutter would see, and
// the weights a pixel gives a tap along it, by which of the two is nearer and
// how far each one's own streak reaches. On the CPU and in a shader, the same
// arithmetic.
namespace EACPModels::Blocks
{
inline constexpr int motionBlurMaxSamples = 32;
inline constexpr int motionBlurMaxTileSize = 32;

struct MotionBlurSettings
{
    bool enabled = false;

    // The share of a frame the shutter stays open: 0.5 is a film camera's
    // 180-degree shutter, 1 streaks over the whole frame's motion.
    float shutterFraction = 0.5f;

    // The taps along the streak, up to motionBlurMaxSamples.
    int samples = 12;

    // The longest streak, in pixels.
    float maxLengthPixels = 32.f;

    // How far apart two depths must be, as a share of the nearer, before one
    // counts as wholly in front of the other.
    float depthSoftness = 0.05f;
};

int motionBlurSampleCount(const MotionBlurSettings& settings);

// The side of the square tiles whose largest streak the gather follows: half
// the longest streak, so a tile and its neighbours reach every pixel a
// streak can cross.
int motionBlurTileSize(const MotionBlurSettings& settings);

int motionBlurTileCount(int pixels, int tileSize);

// The streak in pixels of a pixel that moved motionInUv (a G-buffer's motion)
// on an image of size pixels: the motion over the open shutter, no longer
// than maxLength.
Vec2 motionBlurStreak(Vec2 motionInUv, Vec2 size, float shutter, float maxLength);

GPU::Float2 motionBlurStreak(const GPU::Float2& motionInUv,
                             const GPU::Float2& size,
                             const GPU::Float& shutter,
                             const GPU::Float& maxLength);

// How much a point at depth is in front of one at otherDepth: 1 when nearer
// by more than half the soft extent, 0 when farther by as much, a ramp
// between.
float motionBlurNearer(float depth, float otherDepth, float softness);

GPU::Float motionBlurNearer(const GPU::Float& depth,
                            const GPU::Float& otherDepth,
                            const GPU::Float& softness);

// Whether a streak of a length covers a point a distance away, fading out
// with distance (the cone) or all at once at its end (the cylinder).
float motionBlurCone(float distance, float length);
float motionBlurCylinder(float distance, float length);

GPU::Float motionBlurCone(const GPU::Float& distance, const GPU::Float& length);
GPU::Float motionBlurCylinder(const GPU::Float& distance, const GPU::Float& length);

// The weight a pixel gives a tap distance pixels along the streak: the tap
// when it is in front and its own streak reaches the pixel, what is behind
// when the pixel's streak reaches the tap, and both when they move together.
// A streak is centred on its pixel, so it reaches half its length each way.
float motionBlurTapWeight(float distance,
                          float pixelDepth,
                          float pixelLength,
                          float tapDepth,
                          float tapLength,
                          float softness);

GPU::Float motionBlurTapWeight(const GPU::Float& distance,
                               const GPU::Float& pixelDepth,
                               const GPU::Float& pixelLength,
                               const GPU::Float& tapDepth,
                               const GPU::Float& tapLength,
                               const GPU::Float& softness);
} // namespace EACPModels::Blocks
