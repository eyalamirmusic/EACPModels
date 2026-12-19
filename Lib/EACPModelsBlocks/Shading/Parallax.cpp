#include "Parallax.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks::Shading
{
namespace
{
float refinementWeight(float after, float before)
{
    auto denominator = after - before;
    return std::abs(denominator) > 1e-6f ? after / denominator : 0.f;
}
} // namespace

SurfaceUvGradients surfaceUvGradients(const GPU::Float3& world,
                                      const GPU::Float2& uv,
                                      const GPU::Float3& normal)
{
    using namespace eacp::GPU;

    auto worldX = dfdx(world);
    auto worldY = dfdy(world);
    auto uvX = dfdx(uv);
    auto uvY = dfdy(uv);

    auto acrossY = cross(worldY, normal);
    auto acrossX = cross(normal, worldX);
    auto determinant = dot(worldX, acrossY);
    auto inverse = select(abs(determinant) > 1e-20f, 1.f / determinant, 0.f);

    return {.u = (acrossY * uvX.x() + acrossX * uvY.x()) * inverse,
            .v = (acrossY * uvX.y() + acrossX * uvY.y()) * inverse};
}

Vec2 parallaxRaySpan(const Vec3& uGradient,
                     const Vec3& vGradient,
                     const Vec3& towardEye,
                     const Vec3& normal,
                     float depth)
{
    auto cosine = std::max(dot(towardEye, normal), minimumParallaxCosine);
    auto reach = -depth / cosine;
    return {dot(uGradient, towardEye) * reach, dot(vGradient, towardEye) * reach};
}

GPU::Float2 parallaxRaySpan(const SurfaceUvGradients& gradients,
                            const GPU::Float3& towardEye,
                            const GPU::Float3& normal,
                            const GPU::Float& depth)
{
    using namespace eacp::GPU;

    auto cosine = max(dot(towardEye, normal), minimumParallaxCosine);
    auto reach = -depth / cosine;
    return float2(dot(gradients.u, towardEye), dot(gradients.v, towardEye)) * reach;
}

float parallaxLayerCount(float cosine)
{
    auto facing = std::clamp(cosine, 0.f, 1.f);
    return std::floor(mostParallaxLayers
                      + (fewestParallaxLayers - mostParallaxLayers) * facing + 0.5f);
}

GPU::Float parallaxLayerCount(const GPU::Float& cosine)
{
    using namespace eacp::GPU;

    auto facing = clamp(cosine, 0.f, 1.f);
    return floor(mostParallaxLayers
                 + (fewestParallaxLayers - mostParallaxLayers) * facing + 0.5f);
}

Vec2 parallaxOcclusionOffset(const ParallaxDepthLookup& depthAt,
                             Vec2 raySpan,
                             float layers)
{
    auto step = 1.f / std::max(layers, 1.f);
    auto depth = 0.f;
    auto mapDepth = depthAt(Vec2 {});
    auto previousDepth = depth;
    auto previousMapDepth = mapDepth;

    for (auto layer = 0.f; layer < layers && depth < mapDepth; layer += 1.f)
    {
        previousDepth = depth;
        previousMapDepth = mapDepth;
        depth += step;
        mapDepth = depthAt(raySpan * depth);
    }

    auto weight =
        refinementWeight(mapDepth - depth, previousMapDepth - previousDepth);
    auto hitDepth = std::clamp(depth + (previousDepth - depth) * weight, 0.f, 1.f);
    return raySpan * hitDepth;
}

GPU::Float2 parallaxOcclusionOffset(ComposedProgram& program,
                                    const ParallaxShaderDepthLookup& depthAt,
                                    const GPU::Float2& raySpan,
                                    const GPU::Float& layers)
{
    using namespace eacp::GPU;

    auto step = 1.f / max(layers, 1.f);
    auto depth = program.var(program.constant(0.f));
    auto mapDepth = program.var(depthAt(raySpan * 0.f));
    auto previousDepth = program.var(program.constant(0.f));
    auto previousMapDepth = program.var(mapDepth.get());
    auto layer = program.var(program.constant(0.f));

    auto marchStep = [&]
    {
        previousDepth = depth.get();
        previousMapDepth = mapDepth.get();
        depth = depth.get() + step;
        mapDepth = depthAt(raySpan * depth.get());
        layer = layer.get() + 1.f;
    };

    program.loop(layer.get() < layers && depth.get() < mapDepth.get(), marchStep);

    auto after = mapDepth.get() - depth.get();
    auto before = previousMapDepth.get() - previousDepth.get();
    auto denominator = after - before;
    auto weight = select(abs(denominator) > 1e-6f, after / denominator, 0.f);
    auto hitDepth =
        clamp(depth.get() + (previousDepth.get() - depth.get()) * weight, 0.f, 1.f);
    return raySpan * hitDepth;
}
} // namespace EACPModels::Blocks::Shading
