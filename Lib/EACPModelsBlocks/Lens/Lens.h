#pragma once

#include "../Program/ComposedProgram.h"
#include "LensSettings.h"

// A camera lens's finish for a game's own present or tonemap program:
//
//   LensUniforms lens;                                     // a program member
//   lens.visit(visitor);                                   // reflectMembers
//   auto pixel = fragmentCoordinate();                     // define()
//   auto hdr = loadThroughLens(*this, lens, scene, pixel);
//   hdr = composeBloom(bloom, hdr, bendThroughLens(lens, pixel));
//   hdr = applyVignette(lens, hdr, pixel);
//   auto shown = applyGrain(*this, lens, displayColour, pixel);
//   lens.set(packLens(settings, width, height, seconds));  // each frame
//
// The scene's sampling has to be linear and clamped. Settings that are off
// leave the colour exactly as it was. The streaks are drawn by Bloom::render.
namespace EACPModels::Blocks
{
// The settings for one image, as the shader reads them.
struct PackedLens final
{
    // xy: a texel in uv, zw: a uv's distance in half diagonals.
    Vec4 frame;
    // xy: the vignette's tangent squared per axis of the frame, z: the
    // aberration in half diagonals, w: the distortion.
    Vec4 optics;
    // x: the grain, y: 1 over its size, z: the frame it is drawn for.
    Vec4 film;
};

// seconds animates the grain, 24 new ones a second.
PackedLens
    packLens(const LensSettings& settings, int width, int height, float seconds);

struct LensUniforms final
{
    void visit(GPU::ShaderVisitor& visitor);
    void set(const PackedLens& lens);

    GPU::Uniform<GPU::Float4> frame;
    GPU::Uniform<GPU::Float4> optics;
    GPU::Uniform<GPU::Float4> film;
};

// Where in the scene, in pixels, the barrel distorted image looks from
// fragmentCoordinate; zw are left as they were.
GPU::Float4 bendThroughLens(LensUniforms& lens,
                            const GPU::Float4& fragmentCoordinate);

// The scene at a pixel through the distortion and the aberration, or that very
// texel without them.
GPU::Float3 loadThroughLens(ComposedProgram& program,
                            LensUniforms& lens,
                            GPU::Uniform<GPU::Texture2D>& scene,
                            const GPU::Float4& fragmentCoordinate);

GPU::Float3 applyVignette(LensUniforms& lens,
                          const GPU::Float3& colour,
                          const GPU::Float4& fragmentCoordinate);

// On the display colour, after the tone curve and grading.
GPU::Float3 applyGrain(ComposedProgram& program,
                       LensUniforms& lens,
                       const GPU::Float3& colour,
                       const GPU::Float4& fragmentCoordinate);

// The CPU references, at a uv or a pixel's centre.
float vignetteAt(const PackedLens& lens, const Vec2& uv);

// How far, in uv, red is read from where green is; blue as far the other way.
Vec2 aberrationAt(const PackedLens& lens, const Vec2& uv);

Vec3 grainedColour(const PackedLens& lens, const Vec3& colour, int x, int y);
} // namespace EACPModels::Blocks
