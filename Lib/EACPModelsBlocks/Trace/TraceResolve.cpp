#include "TraceResolve.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

void VisibilityResolveKernel::define()
{
    auto p = threadPosition();
    auto pixel = p.y * gridWidth() + p.x;
    auto present = surfaces.read4(pixel * 2u).w() >= 0.f;
    auto count = max(samples, 1u);
    auto lastLane = max(lanes, 1u) - 1u;

    auto meanOfLane = [&](unsigned laneIndex)
    {
        auto lane = min(unsignedInteger(laneIndex), lastLane);
        auto first = (pixel * (lastLane + 1u) + lane) * count;
        auto sum = var(constant(0.f));
        auto sample = var(0u);
        auto add = [&]
        {
            sum = sum.get() + visibility[first + sample.get()];
            sample = sample.get() + 1u;
        };
        loop(sample.get() < count, add);
        return select(present, sum.get() / toFloat(count), 1.f);
    };

    auto first = meanOfLane(0);
    auto second = meanOfLane(1);
    auto third = meanOfLane(2);
    auto single = lastLane == 0u;
    write(signal,
          pixel,
          float4(first,
                 select(single, first, second),
                 select(single, first, third),
                 1.f));
}

void RadianceResolveKernel::define()
{
    auto p = threadPosition();
    auto pixel = p.y * gridWidth() + p.x;
    auto count = max(samples, 1u);
    auto first = pixel * count;

    auto sum = var(float4(constant(0.f), 0.f, 0.f, 0.f));
    auto sample = var(0u);
    auto add = [&]
    {
        sum = sum.get() + radiance.read4(first + sample.get());
        sample = sample.get() + 1u;
    };
    loop(sample.get() < count, add);

    auto total = sum.get();
    write(signal, pixel, float4(total.xyz() / max(total.w(), 1e-6f), 1.f));
}

void TracedLightingComposeKernel::define()
{
    auto p = threadPosition();
    auto pixel = p.y * gridWidth() + p.x;
    auto surface = surfaces.read4(pixel * 2u);
    auto roughness = surfaces.read4(pixel * 2u + 1u).w();
    auto present = surface.w() >= 0.f;

    auto cutoff = max(effects.w(), 1e-3f);
    auto fade = 1.f - smoothstep(cutoff * 0.75f, cutoff, roughness);
    auto reflectionOn = effects.x() > 0.5f && present;
    auto reflected = reflections.read4(pixel);
    auto weight = select(reflectionOn, fade, 0.f);
    auto reflection = select(reflectionOn,
                             float4(reflected.xyz(), weight),
                             float4(weight, 0.f, 0.f, 0.f));

    auto shadowed = shadows.read4(pixel).xyz();
    auto lit = float3(constant(1.f), 1.f, 1.f);
    auto visible = select(effects.y() > 0.5f && present, shadowed, lit);
    auto occluded =
        select(effects.z() > 0.5f && present, occlusion.read4(pixel).x(), 1.f);

    write(traced, pixel * 3u, reflection);
    write(traced, pixel * 3u + 1u, float4(visible, occluded));
    write(traced, pixel * 3u + 2u, float4(surface.w(), 0.f, 0.f, 0.f));
}
} // namespace EACPModels::Blocks
