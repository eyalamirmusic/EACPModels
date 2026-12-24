#include "MotionBlurPrograms.h"

#include "MotionBlurMaths.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
constexpr auto stillestStreak = 0.5f;

Float3 longerOf(const Float3& candidate, const Float3& longest)
{
    return select(candidate.z() > longest.z(), candidate, longest);
}
} // namespace

MotionBlurRowProgram::MotionBlurRowProgram()
{
    motionImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void MotionBlurRowProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = image.xy();
    auto side = streak.z();
    auto first = floor(fragmentCoordinate().x()) * side + 0.5f;
    auto row = fragmentCoordinate().y();

    auto longest = var(float3(constant(0.f), 0.f, 0.f));
    auto column = var(constant(0.f));

    auto scanPixel = [&]
    {
        auto pixel = float2(first + column.get(), row);
        auto motion = sampleLevel(motionImage, pixel * texel, 0.f).xy();
        auto moved = motionBlurStreak(motion, image.zw(), streak.x(), streak.y());
        longest = longerOf(float3(moved, GPU::length(moved)), longest.get());
        column = column.get() + 1.f;
    };
    loop(column.get() < side, scanPixel);

    setFragment(float4(longest.get(), 1.f));
}

MotionBlurTileProgram::MotionBlurTileProgram()
{
    rowImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void MotionBlurTileProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto across = fragmentCoordinate().x();
    auto side = rows.z();
    auto first = floor(fragmentCoordinate().y()) * side + 0.5f;

    auto longest = var(float3(constant(0.f), 0.f, 0.f));
    auto row = var(constant(0.f));

    auto scanRow = [&]
    {
        auto pixel = float2(across, first + row.get());
        auto candidate = sampleLevel(rowImage, pixel * rows.xy(), 0.f).xyz();
        longest = longerOf(candidate, longest.get());
        row = row.get() + 1.f;
    };
    loop(row.get() < side, scanRow);

    setFragment(float4(longest.get(), 1.f));
}

MotionBlurProgram::MotionBlurProgram()
{
    sceneImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    motionImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    tileImage.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
    compile();
    setVertices(fullscreenCorners);
}

void MotionBlurProgram::define()
{
    auto corner = vertexInput(&FullscreenCornerVertex::position);
    setPosition(float4(corner, 0.f, 1.f));

    auto texel = image.xy();
    auto pixel = fragmentCoordinate().xy();
    auto uv = pixel * texel;
    auto tileCount = tiles.xy();
    auto tile = floor(pixel / streak.z());
    auto softness = tiles.z();

    auto dominant = var(float3(constant(0.f), 0.f, 0.f));

    for (int down = -1; down <= 1; ++down)
        for (int across = -1; across <= 1; ++across)
        {
            auto neighbour = tile
                             + float2(constant(static_cast<float>(across)),
                                      static_cast<float>(down));
            auto at = (neighbour + 0.5f) / tileCount;
            auto candidate = sampleLevel(tileImage, at, 0.f).xyz();
            dominant = longerOf(candidate, dominant.get());
        }

    auto streakAt = [&](const Float4& motion)
    {
        auto moved =
            motionBlurStreak(motion.xy(), image.zw(), streak.x(), streak.y());
        return GPU::length(moved);
    };

    auto centre = sampleLevel(sceneImage, uv, 0.f);
    auto centreMotion = sampleLevel(motionImage, uv, 0.f);
    auto centreDepth = centreMotion.z();
    auto centreLength = streakAt(centreMotion);
    auto centreWeight = 1.f / max(centreLength, 1.f);

    auto along = dominant.get().xy();
    auto count = select(dominant.get().z() < stillestStreak, 0.f, streak.w());

    auto colour = var(centre.xyz() * centreWeight);
    auto total = var(centreWeight);
    auto tap = var(constant(0.f));

    auto gather = [&]
    {
        auto offset = along * ((tap.get() + 0.5f) / count - 0.5f);
        auto at = uv + offset * texel;
        auto tapMotion = sampleLevel(motionImage, at, 0.f);
        auto weight = motionBlurTapWeight(GPU::length(offset),
                                          centreDepth,
                                          centreLength,
                                          tapMotion.z(),
                                          streakAt(tapMotion),
                                          softness);
        colour = colour.get() + sampleLevel(sceneImage, at, 0.f).xyz() * weight;
        total = total.get() + weight;
        tap = tap.get() + 1.f;
    };
    loop(tap.get() < count, gather);

    setFragment(float4(colour.get() / total.get(), centre.w()));
}
} // namespace EACPModels::Blocks
