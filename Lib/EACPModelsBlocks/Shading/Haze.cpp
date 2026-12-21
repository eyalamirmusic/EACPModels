#include "Haze.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
float meanAboveShare(float falloff, float fromHeight, float toHeight)
{
    auto rise = falloff * (toHeight - fromHeight);

    if (std::abs(rise) < 1e-4f)
        return std::exp(-falloff * 0.5f * (fromHeight + toHeight));

    return (std::exp(-falloff * fromHeight) - std::exp(-falloff * toHeight)) / rise;
}

float shareBelowBase(float fromHeight, float toHeight)
{
    auto lowest = std::min(fromHeight, toHeight);
    auto span = std::max(std::abs(toHeight - fromHeight), 1e-6f);
    return std::clamp(-lowest / span, 0.f, 1.f);
}

float meanDensityShare(float falloff, float fromHeight, float toHeight)
{
    auto below = shareBelowBase(fromHeight, toHeight);
    auto above =
        meanAboveShare(falloff, std::max(fromHeight, 0.f), std::max(toHeight, 0.f));
    return below + (1.f - below) * above;
}
} // namespace

float hazeOpticalDepth(const Haze& haze, const Vec3& eye, const Vec3& world)
{
    auto distance = length(world - eye);
    auto inside = std::max(distance - haze.start, 0.f);

    if (inside <= 0.f)
        return 0.f;

    auto entry = lerp(eye, world, std::min(haze.start / distance, 1.f));
    auto share = meanDensityShare(
        haze.heightFalloff, entry.y - haze.baseHeight, world.y - haze.baseHeight);
    return haze.density * inside * share;
}

float hazeAmount(const Haze& haze, const Vec3& eye, const Vec3& world)
{
    return 1.f - std::exp(-hazeOpticalDepth(haze, eye, world));
}

float hazeAmountToward(const Haze& haze, const Vec3& eye, const Vec3& direction)
{
    return hazeAmount(haze, eye, eye + direction * hazeSkyDistance);
}

Vec3 hazeColourToward(const Haze& haze, const Vec3& direction)
{
    auto sunward = std::max(dot(direction, normalize(haze.towardSun)), 0.f);
    return haze.colour + haze.sunColour * std::pow(sunward, haze.sunExponent);
}

Vec3 applyHaze(const Haze& haze,
               const Vec3& colour,
               const Vec3& eye,
               const Vec3& world)
{
    auto fogColour = hazeColourToward(haze, normalize(world - eye));
    return lerp(colour, fogColour, hazeAmount(haze, eye, world));
}
} // namespace EACPModels::Blocks
