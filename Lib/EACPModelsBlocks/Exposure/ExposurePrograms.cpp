#include "ExposurePrograms.h"

#include "../Program/ShaderHelpers.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto measureGrid = 4;

TextureSampling exactClamped()
{
    return {TextureFilter::Nearest, TextureAddressMode::Clamp};
}
} // namespace

LuminanceMeasureProgram::LuminanceMeasureProgram()
{
    source.sampling = smoothClamped();
    compile();
    setVertices(fullscreenCorners);
}

void LuminanceMeasureProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto origin = floor(fragmentCoordinate().xy()) * targetTexelSize;
    auto step = targetTexelSize * (1.f / static_cast<float>(measureGrid));

    auto tap = [&](int x, int y)
    {
        auto offset = float2(step.x() * (static_cast<float>(x) + 0.5f),
                             step.y() * (static_cast<float>(y) + 0.5f));
        auto colour = sampleLevel(source, origin + offset, 0.f).xyz();
        auto luminance = clamp(
            luminanceOf(max(colour, 0.f)), exp2(logRange.x()), exp2(logRange.y()));
        return log2(luminance);
    };

    auto sum = tap(0, 0);

    for (int y = 0; y < measureGrid; ++y)
        for (int x = 0; x < measureGrid; ++x)
            if (x != 0 || y != 0)
                sum = sum + tap(x, y);

    auto mean = sum * (1.f / static_cast<float>(measureGrid * measureGrid));
    setFragment(float4(mean, 0.f, 0.f, 1.f));
}

LuminanceReduceProgram::LuminanceReduceProgram()
{
    source.sampling = smoothClamped();
    compile();
    setVertices(fullscreenCorners);
}

void LuminanceReduceProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto centre = fragmentCoordinate().xy();

    auto tap = [&](float x, float y)
    {
        auto uv = (centre + float2(constant(x), y)) * targetTexelSize;
        return sampleLevel(source, uv, 0.f).x();
    };

    constexpr auto quarter = 1.f / static_cast<float>(luminanceReduction);
    auto sum = tap(-quarter, -quarter) + tap(quarter, -quarter)
               + tap(-quarter, quarter) + tap(quarter, quarter);
    setFragment(float4(sum * 0.25f, 0.f, 0.f, 1.f));
}

ExposureAdaptProgram::ExposureAdaptProgram()
{
    measured.sampling = exactClamped();
    previous.sampling = exactClamped();
    compile();
    setVertices(fullscreenCorners);
}

void ExposureAdaptProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto centre = float2(constant(0.5f), 0.5f);
    auto target = sampleLevel(measured, centre, 0.f).x();
    auto from = sampleLevel(previous, centre, 0.f).x();

    auto share = select(target > from, parameters.x(), parameters.y());
    auto adapted = from + (target - from) * share;
    auto result = select(parameters.z() > 0.5f, adapted, target);
    setFragment(float4(result, 0.f, 0.f, 1.f));
}
} // namespace EACPModels::Blocks
