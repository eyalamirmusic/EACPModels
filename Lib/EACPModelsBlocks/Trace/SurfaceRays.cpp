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
} // namespace

void OcclusionRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto pixel = ray / common.samples;
    auto sample = ray - pixel * common.samples;
    auto surface = readSurface(common, pixel);

    auto random = traceRandomPair(pixel, sample, common.frame);
    auto local = sampleCosineHemisphere(random.first, random.second);
    auto direction = tangentFrameOf(surface.normal).toWorld(local);
    auto reach = select(surface.present, parameters.x(), -1.f);

    write(common.rays, ray * 2u, float4(rayOrigin(common, surface), 0.f));
    write(common.rays, ray * 2u + 1u, float4(direction, reach));
}

void ShadowRayKernel::define()
{
    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto perPixel = unsignedInteger(maxTracedShadowLights) * common.samples;
    auto pixel = ray / perPixel;
    auto withinPixel = ray - pixel * perPixel;
    auto lane = withinPixel / common.samples;
    auto sample = withinPixel - lane * common.samples;
    auto surface = readSurface(common, pixel);
    auto origin = rayOrigin(common, surface);

    auto lightIndex = select(lane == 0u,
                             lightIndices.x(),
                             select(lane == 1u, lightIndices.y(), lightIndices.z()));
    auto record =
        toUInt(max(lightIndex, 0.f)) * unsignedInteger(traceLightRecordCount);
    auto placement = lights.read4(record);
    auto heading = lights.read4(record + 1u);
    auto halfWidth = lights.read4(record + 2u).xyz();
    auto halfHeight = lights.read4(record + 3u).xyz();
    auto kind = placement.w();
    auto size = heading.w();

    auto random = traceRandomPair(pixel, sample * 3u + lane, common.frame, 1u);
    auto u1 = random.first;
    auto u2 = random.second;

    // A directional light: a direction in the cone its angular size spans.
    auto towardSun = -normalize(heading.xyz());
    auto cone = sampleUniformCone(cos(size * 0.5f), u1, u2);
    auto sunDirection = tangentFrameOf(towardSun).toWorld(cone);

    // A point or spot light: a point on a disk as wide as the emitter, facing
    // the surface.
    auto toCentre = placement.xyz() - origin;
    auto axis = normalize(toCentre + float3(constant(0.f), 0.f, 1e-9f));
    auto disk = sampleConcentricDisk(u1, u2) * (size * 0.5f);
    auto across = tangentFrameOf(axis);
    auto diskPoint =
        placement.xyz() + across.tangent * disk.x() + across.bitangent * disk.y();

    // A rect light: a point on its rectangle.
    auto rectPoint = placement.xyz() + halfWidth * (u1 * 2.f - 1.f)
                     + halfHeight * (u2 * 2.f - 1.f);

    auto localDirection =
        select(kind > 2.5f, rectPoint - origin, diskPoint - origin);
    auto directional = kind < 0.5f;
    auto direction = select(directional, sunDirection, localDirection);

    // A point or spot light's ray ends where its emitter's sphere begins, so
    // the lamp it sits in (a bulb, a can's rim) does not shadow its own light.
    auto emitterReach =
        clamp(1.f - size * 0.5f / max(length(localDirection), 1e-6f), 0.f, 0.999f);
    auto localReach = select(kind > 2.5f, constant(0.999f), emitterReach);
    auto reach = select(directional, constant(farAway), localReach);

    auto facesLight = dot(direction, surface.normal) > 0.f;
    auto active = surface.present && lightIndex >= 0.f && facesLight;

    write(common.rays, ray * 2u, float4(origin, 0.f));
    write(
        common.rays, ray * 2u + 1u, float4(direction, select(active, reach, -1.f)));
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
