#include "TraceLights.h"

#include "../Program/VectorPacking.h"
#include "TraceSampling.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
float kindOf(LightType type)
{
    switch (type)
    {
        case LightType::Directional:
            return 0.f;
        case LightType::Point:
            return 1.f;
        case LightType::Spot:
            return 2.f;
        case LightType::Rect:
            return 3.f;
    }

    return 1.f;
}

float emitterSize(const PunctualLight& light)
{
    if (light.type == LightType::Directional && light.size <= 0.f)
        return sunAngularDiameter;

    return std::max(light.size, 0.f);
}

bool tracesShadow(const PunctualLight& light)
{
    return light.castsShadows || light.type == LightType::Rect;
}
} // namespace

Vector<Vec4> traceLightRecords(Span<const PunctualLight> lights)
{
    auto records = Vector<Vec4> {};

    for (const auto& light: lights)
    {
        auto cone = spotConeFactors(light);
        records.add(withW(light.position, kindOf(light.type)));
        records.add(withW(normalize(light.direction), emitterSize(light)));
        records.add(withW(light.halfWidth, light.range));
        records.add(withW(light.halfHeight, cone.scale));
        records.add(withW(light.colour * light.intensity, cone.offset));
    }

    if (records.empty())
        for (int i = 0; i < traceLightRecordCount; ++i)
            records.add(Vec4 {});

    return records;
}

Array<int, maxTracedShadowLights>
    chooseTracedShadowLights(Span<const PunctualLight> lights)
{
    auto chosen = Array<int, maxTracedShadowLights> {};
    chosen.fill(-1);
    auto used = 0;
    auto choose = [&](bool rectLights)
    {
        for (int i = 0; i < lights.size() && used < maxTracedShadowLights; ++i)
            if (tracesShadow(lights[i])
                && (lights[i].type == LightType::Rect) == rectLights)
                chosen[used++] = i;
    };

    choose(true);
    choose(false);
    return chosen;
}

ShaderTraceLight traceLightAt(const GPU::Uniform<GPU::InputBuffer>& lights,
                              const GPU::UInt& light,
                              const GPU::Float3& position)
{
    using namespace eacp::GPU;

    auto at = light * static_cast<unsigned>(traceLightRecordCount);
    auto placement = lights.read4(at);
    auto heading = lights.read4(at + 1u);
    auto extent = lights.read4(at + 2u);
    auto spotScale = lights.read4(at + 3u).w();
    auto emitted = lights.read4(at + 4u);
    auto kind = placement.w();
    auto travel = GPU::normalize(heading.xyz());

    auto toLight = placement.xyz() - position;
    auto distanceSquared = max(GPU::dot(toLight, toLight), 1e-4f);
    auto local = toLight * rsqrt(distanceSquared);
    auto toward = select(kind < 0.5f, -travel, local);

    auto range = extent.w();
    auto ratio = distanceSquared / max(range * range, 1e-8f);
    auto window = clamp(1.f - ratio * ratio, 0.f, 1.f);
    auto falloff = select(range > 0.f, window * window, 1.f) / distanceSquared;
    auto cone = clamp(GPU::dot(travel, -local) * spotScale + emitted.w(), 0.f, 1.f);
    auto facing = max(GPU::dot(travel, -local), 0.f);
    auto shape = select(kind > 2.5f, facing, select(kind > 1.5f, cone * cone, 1.f));
    auto attenuation = select(kind >= 0.5f, falloff * shape, 1.f);
    return {toward, emitted.xyz(), attenuation};
}

ShaderLightRay traceLightRay(const GPU::Uniform<GPU::InputBuffer>& lights,
                             const GPU::UInt& light,
                             const GPU::Float3& origin,
                             const GPU::Float& u1,
                             const GPU::Float& u2)
{
    using namespace eacp::GPU;

    auto record = light * static_cast<unsigned>(traceLightRecordCount);
    auto placement = lights.read4(record);
    auto heading = lights.read4(record + 1u);
    auto halfWidth = lights.read4(record + 2u).xyz();
    auto halfHeight = lights.read4(record + 3u).xyz();
    auto kind = placement.w();
    auto size = heading.w();

    // A directional light: a direction in the cone its angular size spans.
    auto towardSun = -GPU::normalize(heading.xyz());
    auto cone = sampleUniformCone(cos(size * 0.5f), u1, u2);
    auto sunDirection = tangentFrameOf(towardSun).toWorld(cone);

    // A point or spot light: a point on a disk as wide as the emitter, facing
    // the origin.
    auto toCentre = placement.xyz() - origin;
    auto axis =
        GPU::normalize(float3(toCentre.x(), toCentre.y(), toCentre.z() + 1e-9f));
    auto disk = sampleConcentricDisk(u1, u2) * (size * 0.5f);
    auto across = tangentFrameOf(axis);
    auto diskPoint =
        placement.xyz() + across.tangent * disk.x() + across.bitangent * disk.y();

    // A rect light: a point on its rectangle.
    auto rectPoint = placement.xyz() + halfWidth * (u1 * 2.f - 1.f)
                     + halfHeight * (u2 * 2.f - 1.f);

    auto localDirection =
        select(kind > 2.5f, rectPoint - origin, diskPoint - origin);
    auto isLocal = kind >= 0.5f;
    auto direction = select(isLocal, localDirection, sunDirection);

    // A point or spot light's ray ends where its emitter's sphere begins, so
    // the lamp it sits in (a bulb, a can's rim) does not shadow its own light.
    constexpr auto unboundedReach = 1e30f;
    auto emitterReach = clamp(
        1.f - size * 0.5f / max(GPU::length(localDirection), 1e-6f), 0.f, 0.999f);
    auto localReach = select(kind <= 2.5f, emitterReach, 0.999f);
    return {direction, select(isLocal, localReach, unboundedReach)};
}
} // namespace EACPModels::Blocks
