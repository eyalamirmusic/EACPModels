#include "HitShading.h"

#include "TraceLights.h"

#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

Vector<Vec4> traceMaterialRecords(Span<const TraceMaterial> materials)
{
    auto records = Vector<Vec4> {};

    auto add = [&](const TraceMaterial& material)
    {
        const auto& base = material.baseColour;
        const auto& emissive = material.emissive;
        records.add(Vec4 {base.x, base.y, base.z, material.metallic});
        records.add(Vec4 {emissive.x, emissive.y, emissive.z, material.roughness});
    };

    for (const auto& material: materials)
        add(material);

    if (materials.empty())
        add(TraceMaterial {});

    return records;
}

ReflectionShadingKernel::ReflectionShadingKernel()
{
    environment.sampling =
        TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};
    compile();
}

void ReflectionShadingKernel::define()
{
    constexpr auto inversePi = 1.f / std::numbers::pi_v<float>;

    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto samples = toUInt(counts.x());
    auto lightCount = toUInt(counts.y());
    auto lastMaterial = toUInt(max(counts.z() - 1.f, 0.f));
    auto pixel = ray / max(samples, 1u);

    auto originRecord = rays.read4(ray * 2u);
    auto directionRecord = rays.read4(ray * 2u + 1u);
    auto active = directionRecord.w() > originRecord.w();
    auto direction = normalize(directionRecord.xyz());
    auto hit = hits.read4(ray * 2u);
    auto hitIds = hits.read4(ray * 2u + 1u);
    auto found = hit.w() >= 0.f;

    auto maxLevel = environmentTint.w();
    auto tint = environmentTint.xyz();
    auto sky = [&](const Float3& along, const Float& roughness)
    { return sampleLevel(environment, along, roughness * maxLevel).xyz() * tint; };

    auto leftRoughness = surfaces.read4(pixel * 2u + 1u).w();
    auto colour = var(sky(direction, clamp(leftRoughness, 0.f, 1.f) * 0.5f));

    auto shadeHit = [&]
    {
        auto position = originRecord.xyz() + directionRecord.xyz() * hit.w();
        auto normal = select(dot(hit.xyz(), direction) > 0.f, -hit.xyz(), hit.xyz());
        auto record = min(toUInt(max(hitIds.w(), 0.f)), lastMaterial) * 2u;
        auto first = materials.read4(record);
        auto second = materials.read4(record + 1u);
        auto base = first.xyz();
        auto metallic = clamp(first.w(), 0.f, 1.f);
        auto roughness = clamp(second.w(), 0.03f, 1.f);
        auto diffuseColour = base * (1.f - metallic);
        auto f0 = mix(float3(constant(0.04f), 0.04f, 0.04f), base, metallic);

        auto direct = var(float3(constant(0.f), 0.f, 0.f));
        auto light = var(0u);

        auto shadeLight = [&]
        {
            auto at = light.get() * unsignedInteger(traceLightRecordCount);
            auto placement = lights.read4(at);
            auto heading = lights.read4(at + 1u);
            auto extent = lights.read4(at + 2u);
            auto spotScale = lights.read4(at + 3u).w();
            auto emitted = lights.read4(at + 4u);
            auto kind = placement.w();
            auto travel = normalize(heading.xyz());

            auto toLight = placement.xyz() - position;
            auto distanceSquared = max(dot(toLight, toLight), 1e-4f);
            auto local = toLight * rsqrt(distanceSquared);
            auto toward = select(kind < 0.5f, -travel, local);

            auto range = extent.w();
            auto ratio = distanceSquared / max(range * range, 1e-8f);
            auto window = clamp(1.f - ratio * ratio, 0.f, 1.f);
            auto falloff =
                select(range > 0.f, window * window, 1.f) / distanceSquared;
            auto cone =
                clamp(dot(travel, -local) * spotScale + emitted.w(), 0.f, 1.f);
            auto facing = max(dot(travel, -local), 0.f);
            auto shape = select(kind > 2.5f,
                                facing,
                                select(kind > 1.5f, cone * cone, constant(1.f)));
            auto attenuation = select(kind < 0.5f, constant(1.f), falloff * shape);

            auto cosine = max(dot(normal, toward), 0.f);
            direct =
                direct.get()
                + emitted.xyz() * (attenuation * cosine * inversePi) * diffuseColour;
            light = light.get() + 1u;
        };

        loop(light.get() < lightCount, shadeLight);

        auto ambient = sky(normal, constant(1.f)) * diffuseColour
                       + sky(reflect(direction, normal), roughness) * f0;
        colour = direct.get() + ambient + second.xyz();
    };

    ifThen(found, shadeHit);

    write(radiance,
          ray,
          select(active,
                 float4(colour.get(), 1.f),
                 float4(constant(0.f), 0.f, 0.f, 0.f)));
}
} // namespace EACPModels::Blocks
