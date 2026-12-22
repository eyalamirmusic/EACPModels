#include "UpscaleProgram.h"

#include "../Program/CatmullRom.h"
#include "../Program/ShaderHelpers.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

UpscaleProgram::UpscaleProgram()
{
    image.sampling = smoothClamped();
    compile();
    setVertices(fullscreenCorners);
}

void UpscaleProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() * outputTexelSize.xy();
    auto smooth = sampleCatmullRom(image, uv, texelSize);

    auto nearest = floor(uv * texelSize.zw() - 0.5f) + 0.5f;
    auto texelAt = [&](float x, float y)
    {
        auto position = float2(nearest.x() + x, nearest.y() + y);
        return sampleLevel(image, position * texelSize.xy(), 0.f).xyz();
    };

    auto topLeft = texelAt(0.f, 0.f);
    auto topRight = texelAt(1.f, 0.f);
    auto bottomLeft = texelAt(0.f, 1.f);
    auto bottomRight = texelAt(1.f, 1.f);

    auto low = min(min(topLeft, topRight), min(bottomLeft, bottomRight));
    auto high = max(max(topLeft, topRight), max(bottomLeft, bottomRight));
    setFragment(float4(min(max(smooth, low), high), 1.f));
}
} // namespace EACPModels::Blocks
