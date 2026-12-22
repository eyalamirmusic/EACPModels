#pragma once

#include "SceneColour.h"

#include <eacp/GPU/GPU.h>

namespace EACPModels::Render::SceneColourSampling
{
using namespace eacp::GPU;

// Where a refracted lookup lands, kept on the screen: per axis, the offset
// from the fragment's own uv eases to none as it outgrows the room left to the
// border. Offsets under 1 / fullRoom of the room stay whole. Any fullRoom above
// 1.5 keeps the lookups in order across the screen, so none repeat an edge
// texel.
inline Float2 keptOnScreen(const Float2& uv, const Float2& refractedUv)
{
    constexpr auto fullRoom = 2.5f;
    auto kept = [](const Float& from, const Float& to)
    {
        auto offset = to - from;
        auto room = max(select(offset > 0.f, 1.f - from, from), 0.f);
        auto share = clamp(room / max(abs(offset) * fullRoom, 1e-6f), 0.f, 1.f);
        return from + offset * share * share * (3.f - 2.f * share);
    };

    return float2(kept(uv.x(), refractedUv.x()), kept(uv.y(), refractedUv.y()));
}

// Sampling a SceneColourPyramid bound as an InputBuffer, as a texture with a
// clamped trilinear sampler would: uv is (0, 0) at the target's top left and
// level is fractional, between 0 and levelCount - 1. Level l's table entry is
// the buffer's 16-byte record l. Float maths is exact for the record indices,
// which stay far below 2^24.
template <typename Pyramid>
Float3 bilinear(const Pyramid& pyramid, const Float& level, const Float2& uv)
{
    auto entry = pyramid.read4(toUInt(level));
    auto firstRecord = entry.x();
    auto width = entry.y();
    auto height = entry.z();

    auto texel = float2(uv.x() * width, uv.y() * height) - 0.5f;
    auto origin = floor(texel);
    auto weight = texel - origin;

    auto column = [&](const Float& x) { return min(max(x, 0.f), width - 1.f); };
    auto row = [&](const Float& y) { return min(max(y, 0.f), height - 1.f); };
    auto tap = [&](const Float& x, const Float& y)
    {
        auto record = firstRecord + row(y) * width + column(x);
        return pyramid.readHalf4(toUInt(record)).xyz();
    };

    auto x0 = origin.x();
    auto y0 = origin.y();
    auto top = mix(tap(x0, y0), tap(x0 + 1.f, y0), weight.x());
    auto bottom = mix(tap(x0, y0 + 1.f), tap(x0 + 1.f, y0 + 1.f), weight.x());
    return mix(top, bottom, weight.y());
}

template <typename Pyramid>
Float3 trilinear(const Pyramid& pyramid,
                 const Float2& uv,
                 const Float& level,
                 const Float& levelCount)
{
    auto top = max(levelCount - 1.f, 0.f);
    auto clamped = min(max(level, 0.f), top);
    auto lower = floor(clamped);
    auto upper = min(lower + 1.f, top);

    return mix(
        bilinear(pyramid, lower, uv), bilinear(pyramid, upper, uv), clamped - lower);
}
} // namespace EACPModels::Render::SceneColourSampling
