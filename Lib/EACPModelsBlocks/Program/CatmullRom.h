#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// Five bilinear taps standing in for the sixteen of a bicubic Catmull-Rom,
// whose corners weigh little: sharper than bilinear, and exact at a texel's
// centre. The image is read with smoothClamped sampling; texelSize holds a
// texel in uv in xy and the size in texels in zw.
inline GPU::Float3 sampleCatmullRom(const GPU::Texture2D& image,
                                    const GPU::Float2& uv,
                                    const GPU::Float4& texelSize)
{
    auto texel = texelSize.xy();
    auto position = uv * texelSize.zw();
    auto centre = floor(position - 0.5f) + 0.5f;
    auto f = position - centre;

    auto w0 = f * (f * (f * -0.5f + 1.f) - 0.5f);
    auto w1 = f * f * (f * 1.5f - 2.5f) + 1.f;
    auto w2 = f * (f * (f * -1.5f + 2.f) + 0.5f);
    auto w3 = f * f * (f * 0.5f - 0.5f);
    auto w12 = w1 + w2;

    auto uv0 = (centre - 1.f) * texel;
    auto uv3 = (centre + 2.f) * texel;
    auto uv12 = (centre + w2 / w12) * texel;

    auto tap = [&](const GPU::Float& x, const GPU::Float& y)
    { return sampleLevel(image, GPU::float2(x, y), 0.f).xyz(); };

    auto top = w12.x() * w0.y();
    auto left = w0.x() * w12.y();
    auto middle = w12.x() * w12.y();
    auto right = w3.x() * w12.y();
    auto bottom = w12.x() * w3.y();

    auto sum = tap(uv12.x(), uv0.y()) * top + tap(uv0.x(), uv12.y()) * left
               + tap(uv12.x(), uv12.y()) * middle + tap(uv3.x(), uv12.y()) * right
               + tap(uv12.x(), uv3.y()) * bottom;
    return max(sum / (top + left + middle + right + bottom), 0.f);
}
} // namespace EACPModels::Blocks
