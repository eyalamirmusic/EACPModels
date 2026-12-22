#include "GlobalIllumination.h"

#include "HitShading.h"
#include "TraceLights.h"
#include "TraceSampling.h"

#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto lightChoiceStream = 4u;
constexpr auto emitterStream = 5u;

Float luminanceOf(const Float3& colour)
{
    return colour.x() * 0.2126f + colour.y() * 0.7152f + colour.z() * 0.0722f;
}
} // namespace

GlobalIlluminationShadingKernel::GlobalIlluminationShadingKernel()
{
    environment.sampling =
        TextureSampling {TextureFilter::Linear, TextureAddressMode::Clamp};
    compile();
}

void GlobalIlluminationShadingKernel::define()
{
    constexpr auto inversePi = 1.f / std::numbers::pi_v<float>;

    auto p = threadPosition();
    auto ray = p.y * gridWidth() + p.x;
    auto lightCount = toUInt(parameters.x());

    auto originRecord = rays.read4(ray * 2u);
    auto directionRecord = rays.read4(ray * 2u + 1u);
    auto active = directionRecord.w() > originRecord.w();
    auto direction = normalize(directionRecord.xyz());
    auto hit = hits.read4(ray * 2u);
    auto instance = hits.read4(ray * 2u + 1u).w();
    auto found = hit.w() >= 0.f;

    auto unshadowed =
        var(sampleLevel(environment, direction, environmentTint.w()).xyz()
            * environmentTint.xyz());
    auto black = float3(constant(0.f), 0.f, 0.f);
    auto direct = var(black);
    auto lightOrigin = var(black);
    auto lightDirection = var(float3(constant(0.f), 0.f, 1.f));
    auto lightReach = var(constant(-1.f));

    auto shadeHit = [&]
    {
        auto position = originRecord.xyz() + directionRecord.xyz() * hit.w();
        auto normal = select(dot(hit.xyz(), direction) > 0.f, -hit.xyz(), hit.xyz());
        auto material = traceMaterialAt(materials, instance, parameters.y());
        unshadowed = material.emissive;

        auto received = [&](const ShaderTraceLight& light)
        {
            auto cosine = max(dot(normal, light.toward), 0.f);
            return light.radiance * (light.attenuation * cosine);
        };

        auto light = var(0u);
        auto chosen = var(0u);
        auto chosenWeight = var(constant(0.f));
        auto totalWeight = var(constant(0.f));

        auto considerLight = [&]
        {
            auto weight =
                luminanceOf(received(traceLightAt(lights, light.get(), position)));
            auto total = totalWeight.get() + weight;
            auto random =
                traceRandomPair(ray, light.get(), frame, lightChoiceStream).first;
            auto takes = weight > 0.f && random * total < weight;
            chosen = select(takes, light.get(), chosen.get());
            chosenWeight = select(takes, weight, chosenWeight.get());
            totalWeight = total;
            light = light.get() + 1u;
        };

        loop(light.get() < lightCount, considerLight);

        auto aimAtChosen = [&]
        {
            auto origin = position + normal * parameters.z();
            auto random = traceRandomPair(ray, chosen.get(), frame, emitterStream);
            auto toward = traceLightRay(
                lights, chosen.get(), origin, random.first, random.second);
            auto arriving = received(traceLightAt(lights, chosen.get(), position));
            auto inverseProbability = totalWeight.get() / chosenWeight.get();
            auto facesLight = dot(toward.direction, normal) > 0.f;

            direct = select(facesLight,
                            arriving * (inverseProbability * inversePi)
                                * material.diffuseColour(),
                            black);
            lightOrigin = origin;
            lightDirection = toward.direction;
            lightReach = select(facesLight, toward.reach, -1.f);
        };

        ifThen(chosenWeight.get() > 0.f, aimAtChosen);
    };

    ifThen(active && found, shadeHit);

    write(radiance,
          ray * 2u,
          select(active,
                 float4(unshadowed.get(), 1.f),
                 float4(constant(0.f), 0.f, 0.f, 0.f)));
    write(radiance, ray * 2u + 1u, float4(direct.get(), 0.f));
    write(lightRays, ray * 2u, float4(lightOrigin.get(), 0.f));
    write(lightRays, ray * 2u + 1u, float4(lightDirection.get(), lightReach.get()));
}

void GlobalIlluminationResolveKernel::define()
{
    auto p = threadPosition();
    auto pixel = p.y * gridWidth() + p.x;
    auto count = max(samples, 1u);

    auto sum = var(float3(constant(0.f), 0.f, 0.f));
    auto activeRays = var(constant(0.f));
    auto sample = var(0u);
    auto add = [&]
    {
        auto ray = pixel * count + sample.get();
        auto unshadowed = radiance.read4(ray * 2u);
        auto direct = radiance.read4(ray * 2u + 1u).xyz();
        auto gathered = unshadowed.xyz() + direct * visibility[ray];
        auto dimmed = min(brightest / max(luminanceOf(gathered), 1e-6f), 1.f);
        sum = sum.get() + gathered * dimmed;
        activeRays = activeRays.get() + unshadowed.w();
        sample = sample.get() + 1u;
    };
    loop(sample.get() < count, add);

    write(signal, pixel, float4(sum.get() / max(activeRays.get(), 1.f), 1.f));
}
} // namespace EACPModels::Blocks
