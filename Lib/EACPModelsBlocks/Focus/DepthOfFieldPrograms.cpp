#include "DepthOfFieldPrograms.h"

#include "FocusMaths.h"

#include <cmath>
#include <numbers>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

DepthOfFieldProgram::DepthOfFieldProgram()
{
    sceneImage.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
    depthImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void DepthOfFieldProgram::define()
{
    constexpr auto goldenAngle = 2.39996323f;

    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = texelSize.xy();
    auto uv = fragmentCoordinate().xy() * texel;
    auto scale = lens.x();
    auto focus = lens.y();
    auto widest = lens.z();

    auto depthAt = [&](const Float2& at)
    {
        auto stored = sampleLevel(depthImage, at, 0.f);
        return select(lens.w() > 0.5f, 1.f / max(stored.w(), 1e-5f), stored.z());
    };
    auto blurAt = [&](const Float& depth)
    { return abs(circleOfConfusion(depth, scale, focus, widest)); };

    auto centre = sampleLevel(sceneImage, uv, 0.f);
    auto centreDepth = depthAt(uv);
    auto centreBlur = blurAt(centreDepth);

    auto colour = var(centre.xyz());
    auto total = var(constant(1.f));

    for (int tap = 0; tap < depthOfFieldTaps; ++tap)
    {
        auto share = std::sqrt((static_cast<float>(tap) + 0.5f)
                               / static_cast<float>(depthOfFieldTaps));
        auto angle = static_cast<float>(tap) * goldenAngle;
        auto radius = widest * share;
        auto direction =
            float2(texel.x() * std::cos(angle), texel.y() * std::sin(angle));
        auto at = uv + direction * radius;

        auto tapColour = sampleLevel(sceneImage, at, 0.f).xyz();
        auto tapDepth = depthAt(at);
        auto tapBlur = blurAt(tapDepth);
        auto spread =
            select(tapDepth > centreDepth, min(tapBlur, centreBlur * 2.f), tapBlur);
        auto reaches = smoothstep(radius - 0.5f, radius + 0.5f, spread);

        colour = colour.get() + mix(colour.get() / total.get(), tapColour, reaches);
        total = total.get() + 1.f;
    }

    setFragment(float4(colour.get() / total.get(), centre.w()));
}
} // namespace EACPModels::Blocks
