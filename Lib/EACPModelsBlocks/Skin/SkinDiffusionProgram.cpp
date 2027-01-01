#include "SkinDiffusionProgram.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto narrowestSkinBlur = 1.f;
constexpr auto nearestSkinDepth = 1e-4f;

// A half float's depth comes in steps of up to a thousandth of it, wider than
// the scatter radius a few metres away.
constexpr auto halfFloatDepthError = 5e-4f;
} // namespace

SkinDiffusionProgram::SkinDiffusionProgram()
{
    lightImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    albedoImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
}

void SkinDiffusionProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() / axis.zw();
    auto centre = sampleLevel(lightImage, uv, 0.f);
    auto depth = centre.w();
    auto radius = max(sampleLevel(albedoImage, uv, 0.f).w(), 0.f);

    auto nearness = select(depth > 0.f, 1.f / max(depth, nearestSkinDepth), 0.f);
    auto radiusInPixels = radius * nearness * spread.w();
    auto count =
        select(radiusInPixels * spread.y() < narrowestSkinBlur, 0.f, spread.x());
    auto softness = max(radius * spread.z() + depth * halfFloatDepthError, 1e-6f);

    auto light = var(float3(constant(0.f), 0.f, 0.f));
    auto total = var(float3(constant(0.f), 0.f, 0.f));
    auto index = var(constant(0.f));

    auto gatherPixel = [&](const Float& offset, const Float3& share)
    {
        auto at = uv + axis.xy() * offset;
        auto pixel = sampleLevel(lightImage, at, 0.f);
        auto isSkin = select(sampleLevel(albedoImage, at, 0.f).w() > 0.f, 1.f, 0.f);
        auto apart = (pixel.w() - depth) / softness;
        auto weight = share * (isSkin * exp(-(apart * apart)));
        light = light.get() + pixel.xyz() * weight;
        total = total.get() + weight;
    };

    // A tap between two pixels is shared out here, not by a linear sampler,
    // which would mix in light from off the skin or across a gap. Taking the
    // nearest pixel instead makes the width jump as the camera moves.
    auto gather = [&]
    {
        auto tap = taps.read4(toUInt(index.get()));
        auto offset = tap.x() * radiusInPixels;
        auto first = floor(offset);
        auto past = offset - first;
        gatherPixel(first, tap.yzw() * (1.f - past));
        gatherPixel(first + 1.f, tap.yzw() * past);
        index = index.get() + 1.f;
    };
    loop(index.get() < count, gather);

    auto blurred = light.get() / max(total.get(), 1e-6f);
    setFragment(float4(select(count < 1.f, centre.xyz(), blurred), depth));
}
} // namespace EACPModels::Blocks
