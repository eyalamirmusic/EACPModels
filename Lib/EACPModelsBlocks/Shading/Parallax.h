#pragma once

#include "../Program/ComposedProgram.h"

#include <functional>

// Parallax occlusion mapping: a march down the view ray through a height
// field under the surface, giving the texture coordinate offset at which the
// ray meets it. Depths are fractions of the field's full depth (0 at the
// surface, 1 at its floor); the ray's span is the offset, in texture
// coordinates, at which it reaches the floor.
namespace EACPModels::Blocks::Shading
{
// Below this cosine of the view to the surface the span stops growing, so a
// grazing ray reaches no further than 1 / minimumParallaxCosine depths.
constexpr float minimumParallaxCosine = 0.2f;
constexpr float fewestParallaxLayers = 8.f;
constexpr float mostParallaxLayers = 24.f;

// How a texture coordinate changes per world unit across the surface, from
// the fragment's screen-space derivatives of the coordinate and the world
// position (the surface's cotangent frame). Derivatives: call in uniform
// control flow in a fragment stage.
struct SurfaceUvGradients
{
    GPU::Float3 u;
    GPU::Float3 v;
};

SurfaceUvGradients surfaceUvGradients(const GPU::Float3& world,
                                      const GPU::Float2& uv,
                                      const GPU::Float3& normal);

// The offset at which the ray from the eye through the surface point reaches
// `depth` world units below it: -depth / cos * the coordinate's change along
// the surface toward the eye.
Vec2 parallaxRaySpan(const Vec3& uGradient,
                     const Vec3& vGradient,
                     const Vec3& towardEye,
                     const Vec3& normal,
                     float depth);

GPU::Float2 parallaxRaySpan(const SurfaceUvGradients& gradients,
                            const GPU::Float3& towardEye,
                            const GPU::Float3& normal,
                            const GPU::Float& depth);

// Layers to march, more as the view grazes the surface.
float parallaxLayerCount(float cosine);
GPU::Float parallaxLayerCount(const GPU::Float& cosine);

// The field's depth (0..1) at an offset from the fragment's coordinate.
using ParallaxDepthLookup = std::function<float(Vec2 offset)>;
using ParallaxShaderDepthLookup =
    std::function<GPU::Float(const GPU::Float2& offset)>;

// Steps the ray down in `layers` equal depths until it passes below the
// field, then refines linearly between the last two steps. Returns the
// offset to add to the fragment's coordinate. On the GPU the lookup runs in
// a loop, so it must read textures at an explicit level or gradient.
Vec2 parallaxOcclusionOffset(const ParallaxDepthLookup& depthAt,
                             Vec2 raySpan,
                             float layers);

GPU::Float2 parallaxOcclusionOffset(ComposedProgram& program,
                                    const ParallaxShaderDepthLookup& depthAt,
                                    const GPU::Float2& raySpan,
                                    const GPU::Float& layers);
} // namespace EACPModels::Blocks::Shading
