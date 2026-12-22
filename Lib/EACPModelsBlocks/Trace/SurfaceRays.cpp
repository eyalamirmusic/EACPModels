#include "SurfaceRays.h"

#include "TraceLights.h"
#include "TraceSampling.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto farAway = 1e30f;

struct Surface
{
    Float3 normal;
    Float depth;
    Float3 position;
    Float roughness;
    Bool present;
};

Surface readSurface(const SurfaceRayUniforms& common, const UInt& pixel)
{
    auto first = common.surfaces.read4(pixel * 2u);
    auto second = common.surfaces.read4(pixel * 2u + 1u);
    return {first.xyz(), first.w(), second.xyz(), second.w(), first.w() >= 0.f};
}

Float3 rayOrigin(const SurfaceRayUniforms& common, const Surface& surface)
{
    auto offset = common.bias.x() + common.bias.y() * max(surface.depth, 0.f);
    return surface.position + surface.normal * offset;
}

struct RayRecords
{
    Float4 origin;
    Float4 direction;
};

RayRecords hemisphereRay(const SurfaceRayUniforms& common,
                         const UInt& ray,
                         const Float& length,
                         unsigned stream)
{
    auto pixel = ray / common.samples;
    auto sample = ray - pixel * common.samples;
    auto surface = readSurface(common, pixel);

    auto random = traceRandomPair(pixel, sample, common.frame, stream);
    auto local = sampleCosineHemisphere(random.first, random.second);
    auto direction = tangentFrameOf(surface.normal).toWorld(local);
    auto reach = select(surface.present, length, -1.f);

    return {float4(rayOrigin(common, surface), 0.f), float4(direction, reach)};
}
} // namespace

void OcclusionRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto records = hemisphereRay(common, ray, parameters.x(), 0u);
    write(common.rays, ray * 2u, records.origin);
    write(common.rays, ray * 2u + 1u, records.direction);
}

void GlobalIlluminationRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto records = hemisphereRay(common, ray, parameters.x(), 3u);
    write(common.rays, ray * 2u, records.origin);
    write(common.rays, ray * 2u + 1u, records.direction);
}

void ShadowRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto everyLane = constant(static_cast<float>(maxTracedShadowLights));
    auto lanes =
        toUInt(select(lightIndices.w() > 0.5f, lightIndices.w(), everyLane));
    auto perPixel = lanes * common.samples;
    auto pixel = ray / perPixel;
    auto withinPixel = ray - pixel * perPixel;
    auto lane = withinPixel / common.samples;
    auto sample = withinPixel - lane * common.samples;
    auto surface = readSurface(common, pixel);
    auto origin = rayOrigin(common, surface);

    auto lightIndex = select(lane == 0u,
                             lightIndices.x(),
                             select(lane == 1u, lightIndices.y(), lightIndices.z()));
    auto random = traceRandomPair(pixel, sample * 3u + lane, common.frame, 1u);
    auto light = toUInt(max(lightIndex, 0.f));
    auto towardLight =
        traceLightRay(lights, light, origin, random.first, random.second);

    // Past its range a light gives nothing for a shadow to take away.
    auto record = light * static_cast<unsigned>(traceLightRecordCount);
    auto placement = lights.read4(record);
    auto range = lights.read4(record + 2u).w();
    auto directional = placement.w() < 0.5f;
    auto toCentre = placement.xyz() - origin;
    auto reached = directional || range <= 0.f || length(toCentre) < range;

    auto facesLight = dot(towardLight.direction, surface.normal) > 0.f;
    auto active = surface.present && lightIndex >= 0.f && facesLight && reached;

    write(common.rays, ray * 2u, float4(origin, 0.f));
    write(common.rays,
          ray * 2u + 1u,
          float4(towardLight.direction, select(active, towardLight.reach, -1.f)));
}

void ReflectionRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto pixel = ray / common.samples;
    auto sample = ray - pixel * common.samples;
    auto surface = readSurface(common, pixel);
    auto origin = rayOrigin(common, surface);

    auto view = normalize(eye.xyz() - surface.position);
    auto mirrored = reflect(-view, surface.normal);

    auto random = traceRandomPair(pixel, sample, common.frame, 2u);
    auto around = tangentFrameOf(surface.normal);
    auto roughness = clamp(surface.roughness, 0.f, 1.f);
    auto alpha = max(roughness * roughness, 1e-4f);
    auto microfacet = around.toWorld(sampleGgxVisibleNormal(
        around.toLocal(view), alpha, random.first, random.second));
    auto sampled = reflect(-view, microfacet);
    auto aboveSurface = dot(sampled, surface.normal) > 0.f;
    auto isMirror = roughness <= parameters.y();
    auto direction = select(isMirror || !aboveSurface, mirrored, sampled);

    auto traced = surface.present && roughness <= parameters.x()
                  && (!isMirror || sample == 0u);

    write(common.rays, ray * 2u, float4(origin, 0.f));
    write(common.rays,
          ray * 2u + 1u,
          float4(direction, select(traced, constant(farAway), -1.f)));
}
} // namespace EACPModels::Blocks
