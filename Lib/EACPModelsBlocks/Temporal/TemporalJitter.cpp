#include "TemporalJitter.h"

#include <algorithm>

namespace EACPModels::Blocks
{
float getHaltonValue(int index, int base)
{
    auto result = 0.f;
    auto fraction = 1.f;
    auto remaining = std::max(index, 0);

    while (remaining > 0)
    {
        fraction /= static_cast<float>(base);
        result += fraction * static_cast<float>(remaining % base);
        remaining /= base;
    }

    return result;
}

Vec2 getTemporalJitter(int frameIndex, int sampleCount)
{
    auto count = std::max(sampleCount, 1);
    auto index = ((frameIndex % count) + count) % count + 1;
    return {getHaltonValue(index, 2) - 0.5f, getHaltonValue(index, 3) - 0.5f};
}

Vec2 getJitterInClipSpace(const Vec2& jitterPixels, int width, int height)
{
    if (width <= 0 || height <= 0)
        return {};

    return {2.f * jitterPixels.x / static_cast<float>(width),
            -2.f * jitterPixels.y / static_cast<float>(height)};
}

Mat4 getJitteredProjection(const Mat4& projection,
                           const Vec2& jitterPixels,
                           int width,
                           int height)
{
    auto offset = getJitterInClipSpace(jitterPixels, width, height);
    return Mat4::translation({offset.x, offset.y, 0.f}) * projection;
}

Vec2 getMotionInUv(const Vec4& currentClip, const Vec4& previousClip)
{
    if (currentClip.w == 0.f || previousClip.w == 0.f)
        return {};

    auto currentX = currentClip.x / currentClip.w;
    auto currentY = currentClip.y / currentClip.w;
    auto previousX = previousClip.x / previousClip.w;
    auto previousY = previousClip.y / previousClip.w;
    return {(currentX - previousX) * 0.5f, (currentY - previousY) * -0.5f};
}
} // namespace EACPModels::Blocks
