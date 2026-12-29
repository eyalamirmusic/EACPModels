#pragma once

#include "../Common.h"

#include <eacp/GPU/GPU.h>

// ScreenOcclusion's result as a scene's shader reads it: header-only, for the
// shader tool.
namespace EACPModels::Blocks
{
// The light left under a fragment at screenUv (y down) and view depth `depth`,
// ambient in x and direct in y, from the four pixels of the half-size grid
// around it, those of the fragment's own surface first. gridSize is
// ScreenOcclusion::gridSize().
inline GPU::Float2
    sampleScreenOcclusion(const GPU::Uniform<GPU::InputBuffer>& result,
                          const GPU::Float2& gridSize,
                          const GPU::Float2& screenUv,
                          const GPU::Float& depth)
{
    using namespace eacp::GPU;

    constexpr auto sameSurfaceDepth = 0.05f;
    constexpr auto otherSurfaceWeight = 1e-3f;

    auto texel = screenUv * gridSize - 0.5f;
    auto origin = floor(texel);
    auto blend = texel - origin;

    // The light taken away times its weight in xy, and the weight.
    auto tapAt = [&](int right, int below)
    {
        auto x =
            clamp(origin.x() + static_cast<float>(right), 0.f, gridSize.x() - 1.f);
        auto y =
            clamp(origin.y() + static_cast<float>(below), 0.f, gridSize.y() - 1.f);
        auto record = result.read4(toUInt(y * gridSize.x() + x));
        auto across = right == 0 ? 1.f - blend.x() : blend.x();
        auto down = below == 0 ? 1.f - blend.y() : blend.y();
        auto apart = abs(record.z() - depth) / (depth * sameSurfaceDepth);
        auto weight = select(record.z() >= 0.f,
                             across * down * (exp(-apart) + otherSurfaceWeight),
                             0.f);
        return float3((1.f - record.xy()) * weight, weight);
    };

    auto sum = tapAt(0, 0) + tapAt(1, 0) + tapAt(0, 1) + tapAt(1, 1);
    return 1.f - sum.xy() / max(sum.z(), 1e-7f);
}
} // namespace EACPModels::Blocks
