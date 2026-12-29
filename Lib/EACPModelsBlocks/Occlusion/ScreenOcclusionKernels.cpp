#include "ScreenOcclusionKernels.h"

#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto radiusSamples = 12;
constexpr auto contactSamples = 6;
constexpr auto occlusionBlurReach = 2;
constexpr auto wholeTurn = 2.f * std::numbers::pi_v<float>;
constexpr auto goldenAngle = 2.39996323f;

// What makes the foot of a tall wall lose half its light, as it should.
constexpr auto occlusionScale = 2.8f;

// The rise, as a sine, that a rough or curved surface has over its own plane.
constexpr auto surfaceRise = 0.08f;

// What the G-buffer's half-float depth can be out by, as a share of the depth.
constexpr auto depthError = 0.0015f;

constexpr auto blurPlaneTolerance = 0.006f;

Float occlusionNoise(const Float2& pixel)
{
    auto inner = pixel.x() * 0.06711056f + pixel.y() * 0.00583715f;
    auto spread = 52.9829189f * (inner - floor(inner));
    return spread - floor(spread);
}
} // namespace

Float2 OcclusionBlurKernel::blurredAlong(float across, float down)
{
    auto p = threadPosition();
    auto pixel = float2(toFloat(p.x), toFloat(p.y));
    auto size = float2(toFloat(gridWidth()), toFloat(gridHeight()));
    auto axis = float2(constant(across), down);
    auto indexOf = [&](const Float2& at)
    { return toUInt(at.y()) * toUInt(size.x()) + toUInt(at.x()); };

    auto centre = indexOf(pixel);
    auto surface = surfaces.read4(centre * 2u);
    auto position = surfaces.read4(centre * 2u + 1u).xyz();
    auto tolerance = max(surface.w() * blurPlaneTolerance, 1e-4f);
    auto sum = occlusion.read4(centre).xy();
    auto weights = constant(1.f);

    for (int step = -occlusionBlurReach; step <= occlusionBlurReach; ++step)
    {
        if (step == 0)
            continue;

        auto at = clamp(pixel + axis * static_cast<float>(step),
                        float2(constant(0.f), 0.f),
                        size - 1.f);
        auto index = indexOf(at);
        auto tap = surfaces.read4(index * 2u);
        auto tapPosition = surfaces.read4(index * 2u + 1u).xyz();
        auto offPlane = abs(dot(tapPosition - position, surface.xyz()));
        auto facing = max(dot(tap.xyz(), surface.xyz()), 0.f);
        auto weight = select(
            tap.w() >= 0.f, exp(-offPlane / tolerance) * facing * facing, 0.f);
        sum = sum + occlusion.read4(index).xy() * weight;
        weights = weights + weight;
    }

    return select(surface.w() >= 0.f, sum / weights, float2(constant(1.f), 1.f));
}

Float ScreenOcclusionKernel::occludedWithin(const Float& radius,
                                            const Float& pixels,
                                            int samples)
{
    auto p = threadPosition();
    auto width = gridWidth();
    auto size = float2(toFloat(width), toFloat(gridHeight()));
    auto pixel = float2(toFloat(p.x), toFloat(p.y));
    auto index = p.y * width + p.x;
    auto surface = surfaces.read4(index * 2u);
    auto position = surfaces.read4(index * 2u + 1u).xyz();

    auto start = occlusionNoise(pixel) * wholeTurn;
    auto ring = occlusionNoise(float2(pixel.y() + 47.f, pixel.x() + 17.f));
    auto error = max(surface.w(), 0.f) * depthError;
    auto count = static_cast<float>(samples);
    auto sum = constant(0.f);

    for (int i = 0; i < samples; ++i)
    {
        auto step = static_cast<float>(i);
        auto share = (ring + step) / count;
        auto angle = start + step * goldenAngle;
        auto offset = float2(cos(angle), sin(angle)) * max(share * pixels, 1.f);
        auto at = floor(pixel + offset + 0.5f);
        auto inside =
            at.x() >= 0.f && at.y() >= 0.f && at.x() < size.x() && at.y() < size.y();
        auto kept = clamp(at, float2(constant(0.f), 0.f), size - 1.f);
        auto tap = toUInt(kept.y()) * width + toUInt(kept.x());

        auto away = surfaces.read4(tap * 2u + 1u).xyz() - position;
        auto distance = max(length(away), 1e-5f);
        auto rise = (dot(away, surface.xyz()) - error) / distance - surfaceRise;
        auto near = distance / radius;
        auto fade = max(1.f - near * near, 0.f);
        sum = sum + select(inside, max(rise, 0.f) * fade, 0.f);
    }

    return clamp(sum * (occlusionScale / count), 0.f, 1.f);
}

void ScreenOcclusionKernel::define()
{
    auto p = threadPosition();
    auto index = p.y * gridWidth() + p.x;
    auto depth = surfaces.read4(index * 2u).w();
    auto left = var(constant(1.f));
    auto directLeft = var(constant(1.f));

    ifThen(depth >= 0.f,
           [&]
           {
               auto pixelsPerUnit = lens.x() / max(depth, 1e-3f);
               auto pixels = min(reach.x() * pixelsPerUnit, lens.y());
               auto radius = max(pixels / pixelsPerUnit, 1e-4f);
               auto around = occludedWithin(radius, pixels, radiusSamples);

               // Gone where the distance is under a pixel, which would only
               // shimmer.
               auto contactPixels = min(reach.z() * pixelsPerUnit, lens.y());
               auto contactRadius = max(contactPixels / pixelsPerUnit, 1e-4f);
               auto resolved = smoothstep(0.75f, 2.f, contactPixels);
               auto touching =
                   occludedWithin(contactRadius, contactPixels, contactSamples)
                   * resolved;

               left = clamp(1.f - around * reach.y(), 0.f, 1.f)
                      * clamp(1.f - touching * reach.w(), 0.f, 1.f);
               directLeft = clamp(1.f - touching * lens.z(), 0.f, 1.f);
           });

    write(occlusion, index, float4(left.get(), directLeft.get(), 0.f, 0.f));
}

void ScreenOcclusionBlurKernel::define()
{
    auto p = threadPosition();
    auto left = blurredAlong(1.f, 0.f);
    write(blurred, p.y * gridWidth() + p.x, float4(left, 0.f, 0.f));
}

void ScreenOcclusionComposeKernel::define()
{
    auto p = threadPosition();
    auto index = p.y * gridWidth() + p.x;
    auto left = blurredAlong(0.f, 1.f);
    auto depth = surfaces.read4(index * 2u).w();

    write(records, index, float4(left, depth, 0.f));
}
} // namespace EACPModels::Blocks
