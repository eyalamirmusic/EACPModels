#pragma once

#include "../Common.h"

// The arithmetic of temporal antialiasing, which needs no GPU: each frame the
// projection moves by a sub-pixel offset from a Halton (2, 3) sequence, so a
// pixel sees a different point of its footprint every frame, and the
// resolve (TemporalAntialiasing) averages them over time through the
// history.
namespace EACPModels::Blocks
{
enum class KeptDepth
{
    // 1 in alpha.
    None,
    // One over the view depth, averaged over the frames as the colour is.
    Mean,
    // One over the view depth of the closest surface of late, until none is as
    // close nearby: what a thin strand covers now and then is as sharp as it.
    Nearest
};

struct TemporalSettings final
{
    bool operator==(const TemporalSettings&) const = default;

    // Off draws nothing, keeps no history and leaves the projection alone.
    bool enabled = false;

    // How much of each pixel's result is the frame just drawn; the rest is
    // the reprojected history. Lower is smoother and slower to follow change.
    float currentWeight = 0.1f;

    // Jitter positions before the sequence repeats (at least 1).
    int jitterSampleCount = 8;

    // Contrast-adaptive sharpening of the result (TemporalSharpenProgram),
    // which wins back the detail the history's blend softens: 0 draws no
    // pass and gives the resolve as it is, 1 is the strongest.
    float sharpness = 0.f;

    // What the history's alpha holds. DepthOfField reads a depth there (FocusDepth)
    // where one frame's own has the pattern of a dithered surface.
    KeptDepth keptDepth = KeptDepth::None;
};

// The radical inverse of index in base: 0.5, 0.25, 0.75, 0.125... for base 2
// from index 1. Index 0 is 0.
float getHaltonValue(int index, int base);

// The frame's sub-pixel offset in pixels, x to the right and y down, each in
// (-0.5, 0.5): Halton (2, 3) from index 1, repeating every sampleCount frames.
Vec2 getTemporalJitter(int frameIndex, int sampleCount);

// That offset in clip space for a target of width x height pixels, y up.
Vec2 getJitterInClipSpace(const Vec2& jitterPixels, int width, int height);

// The projection moved by the offset: every point it projects lands
// jitterPixels away from where the projection put it.
Mat4 getJitteredProjection(const Mat4& projection,
                           const Vec2& jitterPixels,
                           int width,
                           int height);

// How far a point moved on screen, in uv (x right, y down), from its clip
// position last frame to this one's: what a G-buffer's motion target holds,
// so the resolve reads last frame's colour at uv - motion.
Vec2 getMotionInUv(const Vec4& currentClip, const Vec4& previousClip);
} // namespace EACPModels::Blocks
