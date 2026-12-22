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
        records.add(Vec4 {material.coverage, 0.f, 0.f, 0.f});
    };

    for (const auto& material: materials)
        add(material);

    if (materials.empty())
        add(TraceMaterial {});

    return records;
}

Float3 ShaderTraceMaterial::diffuseColour() const
{
    return baseColour * (1.f - metallic);
}

ShaderTraceMaterial traceMaterialAt(const Uniform<InputBuffer>& materials,
                                    const Float& instance,
                                    const Float& materialCount)
{
    auto last = toUInt(max(materialCount - 1.f, 0.f));
    auto record = min(toUInt(max(instance, 0.f)), last)
                  * static_cast<unsigned>(traceMaterialRecordCount);
    auto first = materials.read4(record);
    auto second = materials.read4(record + 1u);
    auto third = materials.read4(record + 2u);
    return {first.xyz(),
            clamp(first.w(), 0.f, 1.f),
            second.xyz(),
            second.w(),
            clamp(third.x(), 0.f, 1.f)};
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
    auto colour = var(float3(constant(0.f), 0.f, 0.f));

    auto shadeSky = [&]
    { colour = sky(direction, clamp(leftRoughness, 0.f, 1.f) * 0.5f); };

    auto shadeHit = [&]
    {
        auto position = originRecord.xyz() + directionRecord.xyz() * hit.w();
        auto normal = select(dot(hit.xyz(), direction) > 0.f, -hit.xyz(), hit.xyz());
        auto material = traceMaterialAt(materials, hitIds.w(), counts.z());
        auto roughness = clamp(material.roughness, 0.03f, 1.f);
        auto diffuseColour = material.diffuseColour();
        auto f0 = mix(float3(constant(0.04f), 0.04f, 0.04f),
                      material.baseColour,
                      material.metallic);

        auto direct = var(float3(constant(0.f), 0.f, 0.f));
        auto light = var(0u);

        auto shadeLight = [&]
        {
            auto lit = traceLightAt(lights, light.get(), position);
            auto cosine = max(dot(normal, lit.toward), 0.f);
            direct = direct.get()
                     + lit.radiance * (lit.attenuation * cosine * inversePi)
                           * diffuseColour;
            light = light.get() + 1u;
        };

        loop(light.get() < lightCount, shadeLight);

        auto ambient = sky(normal, constant(1.f)) * diffuseColour
                       + sky(reflect(direction, normal), roughness) * f0;
        auto shaded = direct.get() + ambient + material.emissive;
        ifThen(material.coverage < 1.f, shadeSky);
        colour = mix(colour.get(), shaded, material.coverage);
    };

    ifThen(active, [&] { ifThen(found, shadeHit, shadeSky); });

    write(radiance,
          ray,
          select(active,
                 float4(colour.get(), 1.f),
                 float4(constant(0.f), 0.f, 0.f, 0.f)));
}
} // namespace EACPModels::Blocks
