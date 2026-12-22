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
    auto lit = restIsLit > 0u;
    write(signal,
          pixel,
          float4(first,
                 select(lit && lastLane < 1u, 1.f, select(single, first, second)),
                 select(lit && lastLane < 2u, 1.f, select(single, first, third)),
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
    write(signal,
          pixel,
          float4(total.xyz() / max(total.w(), 1e-6f), min(total.w(), 1.f)));
}

// The mean of the reflections traced around this pixel, for one too rough for
// its own: a reader blending the two then darkens neither.
Float3 TracedLightingComposeKernel::nearbyReflection()
{
    auto p = threadPosition();
    auto last = float2(toFloat(gridWidth()), toFloat(gridHeight())) - 1.f;
    auto sum = float4(constant(0.f), 0.f, 0.f, 0.f);

    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0)
                continue;

            auto x = clamp(toFloat(p.x) + static_cast<float>(dx), 0.f, last.x());
            auto y = clamp(toFloat(p.y) + static_cast<float>(dy), 0.f, last.y());
            auto near = reflections.read4(toUInt(y) * gridWidth() + toUInt(x));
            sum = sum + float4(near.xyz(), 1.f) * select(near.w() > 0.f, 1.f, 0.f);
        }

    return sum.xyz() / max(sum.w(), 1.f);
}

void TraceUpsampleKernel::define()
{
    constexpr auto planeTolerance = 0.01f;
    constexpr auto normalPower = 16.f;
    constexpr auto otherSurfaceWeight = 1e-3f;

    auto p = threadPosition();
    auto pixel = p.y * gridWidth() + p.x;
    auto surface = surfaces.read4(pixel * 2u);
    auto upsampled = var(nothingNear);

    auto blendAround = [&]
    {
        auto position = surfaces.read4(pixel * 2u + 1u).xyz();
        auto size = float2(toFloat(gridWidth()), toFloat(gridHeight()));
        auto coarse = coarseSize.xy();
        auto centre = float2(toFloat(p.x), toFloat(p.y)) + 0.5f;
        auto texel = centre / size * coarse - 0.5f;
        auto origin = floor(texel);
        auto blend = texel - origin;

        auto sum = float4(constant(0.f), 0.f, 0.f, 0.f);
        auto weights = constant(0.f);

        for (int corner = 0; corner < 4; ++corner)
        {
            auto right = corner % 2;
            auto below = corner / 2;
            auto x =
                clamp(origin.x() + static_cast<float>(right), 0.f, coarse.x() - 1.f);
            auto y =
                clamp(origin.y() + static_cast<float>(below), 0.f, coarse.y() - 1.f);
            auto index = toUInt(y * coarse.x() + x);
            auto tapSurface = coarseSurfaces.read4(index * 2u);
            auto tapPosition = coarseSurfaces.read4(index * 2u + 1u).xyz();

            auto across = right == 0 ? 1.f - blend.x() : blend.x();
            auto down = below == 0 ? 1.f - blend.y() : blend.y();
            auto offPlane = abs(dot(tapPosition - position, surface.xyz()));
            auto inPlane = exp(-offPlane / max(surface.w() * planeTolerance, 1e-5f));
            auto facing =
                pow(max(dot(surface.xyz(), tapSurface.xyz()), 1e-4f), normalPower);
            auto weight =
                select(tapSurface.w() >= 0.f,
                       across * down * (inPlane * facing + otherSurfaceWeight),
                       0.f);

            sum = sum + coarseSignal.read4(index) * weight;
            weights = weights + weight;
        }

        upsampled = select(weights > 1e-9f, sum / max(weights, 1e-9f), nothingNear);
    };

    ifThen(surface.w() >= 0.f, blendAround);
    write(signal, pixel, upsampled.get());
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
    auto reflected = var(reflections.read4(pixel).xyz());
    ifThen(reflectionOn && roughness > cutoff,
           [&] { reflected = nearbyReflection(); });
    auto weight = select(reflectionOn, fade, 0.f);
    auto reflection = select(reflectionOn,
                             float4(reflected.get(), weight),
                             float4(weight, 0.f, 0.f, 0.f));

    auto shadowed = shadows.read4(pixel).xyz();
    auto lit = float3(constant(1.f), 1.f, 1.f);
    auto visible = select(effects.y() > 0.5f && present, shadowed, lit);
    auto occluded =
        select(effects.z() > 0.5f && present, occlusion.read4(pixel).x(), 1.f);

    auto bouncedLight = select(bouncedOn > 0.5f && present,
                               bounced.read4(pixel).xyz(),
                               float3(constant(0.f), 0.f, 0.f));

    write(traced, pixel * 3u, reflection);
    write(traced, pixel * 3u + 1u, float4(visible, occluded));
    write(traced, pixel * 3u + 2u, float4(surface.w(), bouncedLight));
}
} // namespace EACPModels::Blocks
