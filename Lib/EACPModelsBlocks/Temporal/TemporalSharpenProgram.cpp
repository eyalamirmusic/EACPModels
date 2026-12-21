#include "TemporalSharpenProgram.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto strongestNeighbourWeight = -0.2f;
} // namespace

TemporalSharpenProgram::TemporalSharpenProgram()
{
    image.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void TemporalSharpenProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = texelSize.xy();
    auto uv = fragmentCoordinate().xy() * texel;
    auto at = [&](float x, float y)
    {
        auto offset = float2(texel.x() * x, texel.y() * y);
        return sampleLevel(image, uv + offset, 0.f).xyz();
    };

    auto centre = at(0.f, 0.f);
    auto up = at(0.f, -1.f);
    auto down = at(0.f, 1.f);
    auto left = at(-1.f, 0.f);
    auto right = at(1.f, 0.f);

    auto low = min(centre, min(min(up, down), min(left, right)));
    auto high = max(centre, max(max(up, down), max(left, right)));

    auto strength = min(max(parameters.x(), 0.f), 1.f);
    auto weight = strength * strongestNeighbourWeight;
    auto sharpened =
        (centre + (up + down + left + right) * weight) / (weight * 4.f + 1.f);
    auto held = min(max(sharpened, low), high);
    setFragment(float4(max(held, 0.f), 1.f));
}
} // namespace EACPModels::Blocks
