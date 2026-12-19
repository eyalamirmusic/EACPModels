#include "SheenBrdf.h"

#include "SpecularBrdf.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
using eacp::Maths::pi;

float charlieDistribution(float nDotH, float roughness)
{
    auto alpha = std::max(roughness * roughness, 1e-4f);
    auto inverse = 1.f / alpha;
    auto sinSquared = std::max(1.f - nDotH * nDotH, 0.f);
    return (2.f + inverse) * std::pow(sinSquared, inverse * 0.5f) / (2.f * pi);
}

float sheenVisibility(float nDotL, float nDotV)
{
    auto denominator = 4.f * (nDotL + nDotV - nDotL * nDotV);
    return 1.f / std::max(denominator, 1e-4f);
}

float sheenDirectionalAlbedo(float nDotV, float roughness, int sampleCount)
{
    auto cosV = std::clamp(nDotV, 1e-4f, 1.f);
    auto view = Vec3 {std::sqrt(1.f - cosV * cosV), 0.f, cosV};
    auto count = static_cast<std::uint32_t>(std::max(sampleCount, 1));
    auto sum = 0.f;

    // Uniform over the hemisphere: pdf 1 / (2 pi).
    for (auto i = std::uint32_t {}; i < count; ++i)
    {
        auto xi = hammersley(i, count);
        auto cosL = xi.x;
        auto sinL = std::sqrt(std::max(1.f - cosL * cosL, 0.f));
        auto phi = 2.f * pi * xi.y;
        auto light = Vec3 {sinL * std::cos(phi), sinL * std::sin(phi), cosL};
        auto half = normalize(light + view);
        sum += charlieDistribution(half.z, roughness) * sheenVisibility(cosL, cosV)
               * cosL;
    }

    return std::clamp(sum * 2.f * pi / static_cast<float>(count), 0.f, 1.f);
}
} // namespace EACPModels
