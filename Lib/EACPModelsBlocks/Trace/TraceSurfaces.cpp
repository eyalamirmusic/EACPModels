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
} // namespace

GBufferSurfaceKernel::GBufferSurfaceKernel()
{
    auto exact = TextureSampling {TextureFilter::Nearest, TextureAddressMode::Clamp};
    surfaceImage.sampling = exact;
    motionImage.sampling = exact;
    compile();
}

void GBufferSurfaceKernel::define()
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto index = p.y * width + p.x;
    auto traceSize = float2(toFloat(width), toFloat(gridHeight()));
    auto full = fullSize.xy();

    auto centre = (float2(toFloat(p.x), toFloat(p.y)) + 0.5f) / traceSize;
    auto texel = min(floor(centre * full), full - 1.f);
    auto texelCentre = (texel + 0.5f) / full;
    auto surface = fetch(surfaceImage, toInt(texel));
    auto motion = fetch(motionImage, toInt(texel));

    auto drawn = motion.w() > 0.5f && dot(surface.xyz(), surface.xyz()) > 1e-8f;
    auto depth = motion.z();
    auto ndcX = texelCentre.x() * 2.f - 1.f;
    auto ndcY = 1.f - texelCentre.y() * 2.f;
    auto position = camera.pointAt(ndcX, ndcY, depth);
    auto normal = normalize(select(drawn, surface.xyz(), camera.forward.xyz()));
    auto facing = towardViewer(normal, camera.eye.xyz() - position);

    write(surfaces, index * 2u, float4(facing, select(drawn, depth, -1.f)));
    write(surfaces, index * 2u + 1u, float4(position, surface.w()));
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
