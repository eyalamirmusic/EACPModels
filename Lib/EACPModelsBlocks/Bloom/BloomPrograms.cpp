#include "BloomPrograms.h"

#include "../Program/ShaderHelpers.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
Float3 thresholded(const Float3& colour, const Float4& curve)
{
    auto brightest = max(colour.x(), max(colour.y(), colour.z()));
    auto knee = min(max(brightest - curve.y(), 0.f), curve.z());
    knee = curve.w() * knee * knee;

    auto kept = max(knee, brightest - curve.x()) / max(brightest, 1e-4f);
    return select(curve.x() > 0.f, colour * kept, colour);
}
} // namespace

BloomDownsampleProgram::BloomDownsampleProgram()
{
    source.sampling = smoothClamped();
    compile();
    setVertices(bloomCorners);
}

void BloomDownsampleProgram::define()
{
    auto corner = vertexInput(&BloomCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() * targetTexelSize;
    auto tap = [&](float x, float y)
    {
        auto offset = float2(sourceTexelSize.x() * x, sourceTexelSize.y() * y);
        return sampleLevel(source, uv + offset, 0.f).xyz();
    };

    auto a = tap(-2.f, -2.f);
    auto b = tap(0.f, -2.f);
    auto c = tap(2.f, -2.f);
    auto d = tap(-2.f, 0.f);
    auto e = tap(0.f, 0.f);
    auto f = tap(2.f, 0.f);
    auto g = tap(-2.f, 2.f);
    auto h = tap(0.f, 2.f);
    auto i = tap(2.f, 2.f);
    auto j = tap(-1.f, -1.f);
    auto k = tap(1.f, -1.f);
    auto l = tap(-1.f, 1.f);
    auto m = tap(1.f, 1.f);

    auto isKaris = karisAverage > 0.5f;
    auto weighted = [&](const Float3& box, float weight)
    {
        auto karis = 1.f / (luminanceOf(box) + 1.f);
        return select(isKaris, karis * weight, weight);
    };

    auto centre = (j + k + l + m) * 0.25f;
    auto topLeft = (a + b + d + e) * 0.25f;
    auto topRight = (b + c + e + f) * 0.25f;
    auto bottomLeft = (d + e + g + h) * 0.25f;
    auto bottomRight = (e + f + h + i) * 0.25f;

    auto centreWeight = weighted(centre, 0.5f);
    auto topLeftWeight = weighted(topLeft, 0.125f);
    auto topRightWeight = weighted(topRight, 0.125f);
    auto bottomLeftWeight = weighted(bottomLeft, 0.125f);
    auto bottomRightWeight = weighted(bottomRight, 0.125f);

    auto sum = centre * centreWeight + topLeft * topLeftWeight
               + topRight * topRightWeight + bottomLeft * bottomLeftWeight
               + bottomRight * bottomRightWeight;
    auto total = centreWeight + topLeftWeight + topRightWeight + bottomLeftWeight
                 + bottomRightWeight;

    auto filtered = thresholded(max(sum / total, 0.f), threshold);
    setFragment(float4(filtered, 1.f));
}

BloomUpsampleProgram::BloomUpsampleProgram()
{
    source.sampling = smoothClamped();
    compile();
    setVertices(bloomCorners);
}

void BloomUpsampleProgram::define()
{
    auto corner = vertexInput(&BloomCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto uv = fragmentCoordinate().xy() * targetTexelSize;
    auto spread = sourceTexelSize * radius;
    auto tap = [&](float x, float y)
    {
        auto offset = float2(spread.x() * x, spread.y() * y);
        return sampleLevel(source, uv + offset, 0.f).xyz();
    };

    auto centre = tap(0.f, 0.f) * 4.f;
    auto edges =
        (tap(-1.f, 0.f) + tap(1.f, 0.f) + tap(0.f, -1.f) + tap(0.f, 1.f)) * 2.f;
    auto corners = tap(-1.f, -1.f) + tap(1.f, -1.f) + tap(-1.f, 1.f) + tap(1.f, 1.f);

    setFragment(float4((centre + edges + corners) * (1.f / 16.f), 1.f));
}
} // namespace EACPModels::Blocks
