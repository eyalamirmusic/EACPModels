#include "MotionBlurMaths.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto smallestExtent = 1e-3f;
} // namespace

int motionBlurSampleCount(const MotionBlurSettings& settings)
{
    return std::clamp(settings.samples, 1, motionBlurMaxSamples);
}

int motionBlurTileSize(const MotionBlurSettings& settings)
{
    auto half = std::ceil(std::max(settings.maxLengthPixels, 0.f) * 0.5f);
    return std::clamp(static_cast<int>(half), 2, motionBlurMaxTileSize);
}

int motionBlurTileCount(int pixels, int tileSize)
{
    auto side = std::max(tileSize, 1);
    return std::max((pixels + side - 1) / side, 1);
}

Vec2 motionBlurStreak(Vec2 motionInUv, Vec2 size, float shutter, float maxLength)
{
    auto x = motionInUv.x * size.x * shutter;
    auto y = motionInUv.y * size.y * shutter;
    auto length = std::sqrt(x * x + y * y);
    auto limit = std::max(maxLength, 0.f);
    auto scale = length > limit ? limit / length : 1.f;
    return {x * scale, y * scale};
}

GPU::Float2 motionBlurStreak(const GPU::Float2& motionInUv,
                             const GPU::Float2& size,
                             const GPU::Float& shutter,
                             const GPU::Float& maxLength)
{
    using namespace eacp::GPU;

    auto streak = motionInUv * size * shutter;
    auto length = GPU::length(streak);
    auto limit = max(maxLength, 0.f);
    return streak * select(length > limit, limit / max(length, 1e-6f), 1.f);
}

float motionBlurNearer(float depth, float otherDepth, float softness)
{
    auto extent = std::max(softness * std::min(depth, otherDepth), smallestExtent);
    return std::clamp(0.5f + (otherDepth - depth) / extent, 0.f, 1.f);
}

GPU::Float motionBlurNearer(const GPU::Float& depth,
                            const GPU::Float& otherDepth,
                            const GPU::Float& softness)
{
    using namespace eacp::GPU;

    auto extent = max(softness * min(depth, otherDepth), smallestExtent);
    return clamp(0.5f + (otherDepth - depth) / extent, 0.f, 1.f);
}

float motionBlurCone(float distance, float length)
{
    return std::clamp(1.f - distance / std::max(length, smallestExtent), 0.f, 1.f);
}

float motionBlurCylinder(float distance, float length)
{
    return std::clamp(length - distance + 0.5f, 0.f, 1.f);
}

GPU::Float motionBlurCone(const GPU::Float& distance, const GPU::Float& length)
{
    using namespace eacp::GPU;

    return clamp(1.f - distance / max(length, smallestExtent), 0.f, 1.f);
}

GPU::Float motionBlurCylinder(const GPU::Float& distance, const GPU::Float& length)
{
    using namespace eacp::GPU;

    return clamp(length - distance + 0.5f, 0.f, 1.f);
}

float motionBlurTapWeight(float distance,
                          float pixelDepth,
                          float pixelLength,
                          float tapDepth,
                          float tapLength,
                          float softness)
{
    auto tapReach = tapLength * 0.5f;
    auto pixelReach = pixelLength * 0.5f;
    auto tapInFront = motionBlurNearer(tapDepth, pixelDepth, softness);
    auto tapBehind = motionBlurNearer(pixelDepth, tapDepth, softness);
    auto together = motionBlurCylinder(distance, tapReach)
                    * motionBlurCylinder(distance, pixelReach);
    return tapInFront * motionBlurCone(distance, tapReach)
           + tapBehind * motionBlurCone(distance, pixelReach) + 2.f * together;
}

GPU::Float motionBlurTapWeight(const GPU::Float& distance,
                               const GPU::Float& pixelDepth,
                               const GPU::Float& pixelLength,
                               const GPU::Float& tapDepth,
                               const GPU::Float& tapLength,
                               const GPU::Float& softness)
{
    auto tapReach = tapLength * 0.5f;
    auto pixelReach = pixelLength * 0.5f;
    auto tapInFront = motionBlurNearer(tapDepth, pixelDepth, softness);
    auto tapBehind = motionBlurNearer(pixelDepth, tapDepth, softness);
    auto together = motionBlurCylinder(distance, tapReach)
                    * motionBlurCylinder(distance, pixelReach);
    return tapInFront * motionBlurCone(distance, tapReach)
           + tapBehind * motionBlurCone(distance, pixelReach) + 2.f * together;
}
} // namespace EACPModels::Blocks
