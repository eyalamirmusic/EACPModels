#include "TraceSurfaces.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
Float3 towardViewer(const Float3& normal, const Float3& toViewer)
{
    return select(dot(normal, toViewer) < 0.f, -normal, normal);
}

constexpr auto overlayDepthTolerance = 1e-3f;
constexpr auto nothingBehind = 1e30f;

TextureSampling exactSampling()
{
    return {TextureFilter::Nearest, TextureAddressMode::Clamp};
}

Float2 gBufferTexelUnder(const Float2& pixel,
                         const Float2& traceSize,
                         const Float2& full)
{
    auto centre = (pixel + 0.5f) / traceSize;
    return min(floor(centre * full), full - 1.f);
}

Bool isDrawn(const Float4& surface, const Float4& motion)
{
    return motion.w() > 0.5f && dot(surface.xyz(), surface.xyz()) > 1e-8f;
}

struct SurfaceRecords
{
    Float4 normalAndDepth;
    Float4 positionAndRoughness;
};

SurfaceRecords gBufferSurfaceRecords(const TraceCameraUniforms& camera,
                                     const Float2& texel,
                                     const Float2& full,
                                     const Float4& surface,
                                     const Float4& motion,
                                     const Bool& drawn)
{
    auto texelCentre = (texel + 0.5f) / full;
    auto depth = motion.z();
    auto ndcX = texelCentre.x() * 2.f - 1.f;
    auto ndcY = 1.f - texelCentre.y() * 2.f;
    auto position = camera.pointAt(ndcX, ndcY, depth);
    auto normal = normalize(select(drawn, surface.xyz(), camera.forward.xyz()));
    auto facing = towardViewer(normal, camera.eye.xyz() - position);

    return {float4(facing, select(drawn, depth, -1.f)),
            float4(position, surface.w())};
}
} // namespace

GBufferSurfaceKernel::GBufferSurfaceKernel()
{
    surfaceImage.sampling = exactSampling();
    motionImage.sampling = exactSampling();
    compile();
}

void GBufferSurfaceKernel::define()
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto index = p.y * width + p.x;
    auto traceSize = float2(toFloat(width), toFloat(gridHeight()));
    auto full = fullSize.xy();

    auto pixel = float2(toFloat(p.x), toFloat(p.y));
    auto texel = gBufferTexelUnder(pixel, traceSize, full);
    auto surface = fetch(surfaceImage, toInt(texel));
    auto motion = fetch(motionImage, toInt(texel));
    auto records = gBufferSurfaceRecords(
        camera, texel, full, surface, motion, isDrawn(surface, motion));

    write(surfaces, index * 2u, records.normalAndDepth);
    write(surfaces, index * 2u + 1u, records.positionAndRoughness);
}

GBufferOverlaySurfaceKernel::GBufferOverlaySurfaceKernel()
{
    surfaceImage.sampling = exactSampling();
    motionImage.sampling = exactSampling();
    behindMotionImage.sampling = exactSampling();
    compile();
}

void GBufferOverlaySurfaceKernel::define()
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto index = p.y * width + p.x;
    auto traceSize = float2(toFloat(width), toFloat(gridHeight()));
    auto full = fullSize.xy();

    auto pixel = float2(toFloat(p.x), toFloat(p.y));
    auto texel = gBufferTexelUnder(pixel, traceSize, full);
    auto surface = fetch(surfaceImage, toInt(texel));
    auto motion = fetch(motionImage, toInt(texel));
    auto behind = fetch(behindMotionImage, toInt(texel));

    auto behindDepth = select(behind.w() > 0.5f, behind.z(), nothingBehind);
    auto drawnOver = motion.z() < behindDepth * (1.f - overlayDepthTolerance);
    auto records = gBufferSurfaceRecords(
        camera, texel, full, surface, motion, isDrawn(surface, motion) && drawnOver);

    write(surfaces, index * 2u, records.normalAndDepth);
    write(surfaces, index * 2u + 1u, records.positionAndRoughness);
}

void HitSurfaceKernel::define()
{
    auto i = threadId();
    auto origin = rays.read4(i * 2u).xyz();
    auto direction = rays.read4(i * 2u + 1u).xyz();
    auto hit = hits.read4(i * 2u);
    auto facing = towardViewer(hit.xyz(), -direction);
    auto position = origin + direction * hit.w();

    write(surfaces, i * 2u, float4(facing, hit.w()));
    write(surfaces, i * 2u + 1u, float4(position, 1.f));
}
} // namespace EACPModels::Blocks
