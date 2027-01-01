#include "Skin.h"

#include <EACPModels/Lighting/BurleyDiffusion.h>
#include <EACPModels/Lighting/SpecularBrdf.h>

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto grazingSkinCosine = 1e-4f;
constexpr auto skinLineSteps = 512;

float skinGgxDistribution(float nDotH, float roughness)
{
    return ggxDistribution(nDotH, roughness);
}

float skinGgxVisibility(float nDotV, float nDotL, float roughness)
{
    return smithGgxCorrelatedVisibility(nDotV, nDotL, roughness);
}

GPU::Float skinGgxDistribution(const GPU::Float& nDotH, const GPU::Float& roughness)
{
    auto alpha = roughness * roughness;
    auto alphaSquared = alpha * alpha;
    auto denominator = nDotH * nDotH * (alphaSquared - 1.f) + 1.f;
    return alphaSquared / (eacp::Maths::pi * denominator * denominator);
}

GPU::Float skinGgxVisibility(const GPU::Float& nDotV,
                             const GPU::Float& nDotL,
                             const GPU::Float& roughness)
{
    using namespace eacp::GPU;

    auto alpha = roughness * roughness;
    auto alphaSquared = alpha * alpha;
    auto viewTerm =
        nDotL * sqrt(nDotV * nDotV * (1.f - alphaSquared) + alphaSquared);
    auto lightTerm =
        nDotV * sqrt(nDotL * nDotL * (1.f - alphaSquared) + alphaSquared);
    return 0.5f / (viewTerm + lightTerm);
}

// Each term once for float and GPU::Float: the unqualified calls find the
// standard functions for one and the shader's for the other.
template <typename Scalar>
Scalar clampedSkinTerm(const Scalar& value, float low, float high)
{
    using std::max;
    using std::min;
    return min(max(value, low), high);
}

template <typename Scalar>
Scalar skinShareBeyond(const Scalar& distance, const Scalar& shapeDistance)
{
    using std::exp;
    using std::max;

    auto ratio = max(distance, 0.f) / max(shapeDistance, burleyShortestShape);
    return exp(-ratio) * 0.25f + exp(-ratio / 3.f) * 0.75f;
}

template <typename Scalar, typename Angles>
Scalar skinSpecularOf(const SkinSpecularTerms<Scalar>& specular,
                      const Angles& angles,
                      const Scalar& roughness)
{
    auto nDotL = clampedSkinTerm(angles.nDotL, grazingSkinCosine, 1.f);
    auto nDotV = clampedSkinTerm(angles.nDotV, grazingSkinCosine, 1.f);
    auto nDotH = clampedSkinTerm(angles.nDotH, 0.f, 1.f);

    auto lobe = [&](const Scalar& multiplier)
    {
        auto scaled =
            clampedSkinTerm(roughness * multiplier, skinMinimumRoughness, 1.f);
        return skinGgxDistribution(nDotH, scaled)
               * skinGgxVisibility(nDotV, nDotL, scaled);
    };

    auto lobes = lobe(specular.tightRoughness) * specular.tightShare
                 + lobe(specular.broadRoughness) * (1.f - specular.tightShare);

    auto away = 1.f - clampedSkinTerm(angles.vDotH, 0.f, 1.f);
    auto awaySquared = away * away;
    auto fresnel = specular.reflectance
                   + (1.f - specular.reflectance) * awaySquared * awaySquared * away;
    return lobes * fresnel;
}

template <typename Scalar>
Scalar skinSpecularOcclusionOf(const Scalar& nDotV,
                               const Scalar& ambientOcclusion,
                               const Scalar& roughness)
{
    using std::exp;
    using std::pow;

    auto open = clampedSkinTerm(ambientOcclusion, 0.f, 1.f);
    auto facing = clampedSkinTerm(nDotV, grazingSkinCosine, 1.f);
    auto rough = clampedSkinTerm(roughness, 0.f, 1.f);
    auto exponent = exp((rough * 16.f + 1.f) * -0.69314718f);
    return clampedSkinTerm(pow(facing + open, exponent) - 1.f + open, 0.f, 1.f);
}

template <typename Scalar>
Scalar skinCavityOf(const Scalar& cavity, const Scalar& strength)
{
    auto closed = 1.f - clampedSkinTerm(cavity, 0.f, 1.f);
    return 1.f - closed * clampedSkinTerm(strength, 0.f, 1.f);
}

// The share of the light landing within `distance` of a line through where it
// went in: the radial share within distance / cos(angle), over every angle.
Vec3 skinShareWithinLine(float distance, const Vec3& shapeDistance)
{
    auto beyond = Vec3 {};

    for (int step = 0; step < skinLineSteps; ++step)
    {
        auto angle = (static_cast<float>(step) + 0.5f) * eacp::Maths::halfPi
                     / static_cast<float>(skinLineSteps);
        beyond =
            beyond + skinTransmission(distance / std::cos(angle), shapeDistance);
    }

    return Vec3 {1.f, 1.f, 1.f} - beyond / static_cast<float>(skinLineSteps);
}
} // namespace

Vec3 skinShapeDistance(const SkinProfile& profile)
{
    auto result = Vec3 {};

    for (int channel = 0; channel < Vec3::size; ++channel)
        result[channel] = burleyShapeDistance(profile.scatterRadius[channel],
                                              profile.surfaceAlbedo[channel]);

    return result;
}

Vec3 skinDiffusion(float distance, const Vec3& shapeDistance)
{
    return {burleyDiffusion(distance, shapeDistance.x),
            burleyDiffusion(distance, shapeDistance.y),
            burleyDiffusion(distance, shapeDistance.z)};
}

GPU::Float3 skinDiffusion(const GPU::Float& distance,
                          const GPU::Float3& shapeDistance)
{
    return GPU::float3(burleyDiffusion<GPU::Float>(distance, shapeDistance.x()),
                       burleyDiffusion<GPU::Float>(distance, shapeDistance.y()),
                       burleyDiffusion<GPU::Float>(distance, shapeDistance.z()));
}

Vector<SkinKernelTap>
    skinBlurKernel(const SkinProfile& profile, int sampleCount, float reach)
{
    auto side = std::max(sampleCount, 1) / 2;
    const auto& radius = profile.scatterRadius;
    auto extent = std::max({radius.x, radius.y, radius.z, 0.f}) * reach;
    auto shape = skinShapeDistance(profile);

    auto offsetOf = [&](int ring)
    {
        auto along =
            static_cast<float>(ring) / static_cast<float>(std::max(side, 1));
        return extent * along * along;
    };

    auto shares = Vector<Vec3> {};
    auto within = Vec3 {};

    for (int ring = 0; ring <= side; ++ring)
    {
        auto edge =
            ring < side ? (offsetOf(ring) + offsetOf(ring + 1)) * 0.5f : extent;
        auto next = skinShareWithinLine(edge, shape);
        shares.add(next - within);
        within = next;
    }

    auto weightOf = [&](int ring)
    {
        auto weight = Vec3 {};

        for (int channel = 0; channel < Vec3::size; ++channel)
        {
            auto total = within[channel];
            auto share = total > 0.f ? shares[ring][channel] / total
                         : ring == 0 ? 1.f
                                     : 0.f;
            weight[channel] = ring == 0 ? share : share * 0.5f;
        }

        return weight;
    };

    auto taps = Vector<SkinKernelTap> {};

    for (int index = -side; index <= side; ++index)
    {
        auto ring = std::abs(index);
        auto offset = index < 0 ? -offsetOf(ring) : offsetOf(ring);
        taps.add(SkinKernelTap {offset, weightOf(ring)});
    }

    return taps;
}

Vec3 skinTransmission(float thickness, const Vec3& shapeDistance)
{
    return {skinShareBeyond(thickness, shapeDistance.x),
            skinShareBeyond(thickness, shapeDistance.y),
            skinShareBeyond(thickness, shapeDistance.z)};
}

GPU::Float3 skinTransmission(const GPU::Float& thickness,
                             const GPU::Float3& shapeDistance)
{
    return GPU::float3(skinShareBeyond<GPU::Float>(thickness, shapeDistance.x()),
                       skinShareBeyond<GPU::Float>(thickness, shapeDistance.y()),
                       skinShareBeyond<GPU::Float>(thickness, shapeDistance.z()));
}

float skinSpecular(const SkinSpecular& specular,
                   const SkinSpecularAngles& angles,
                   float roughness)
{
    return skinSpecularOf(specular, angles, roughness);
}

GPU::Float skinSpecular(const SkinSpecularValues& specular,
                        const SkinSpecularAngleValues& angles,
                        const GPU::Float& roughness)
{
    return skinSpecularOf(specular, angles, roughness);
}

float skinSpecularOcclusion(float nDotV, float ambientOcclusion, float roughness)
{
    return skinSpecularOcclusionOf(nDotV, ambientOcclusion, roughness);
}

GPU::Float skinSpecularOcclusion(const GPU::Float& nDotV,
                                 const GPU::Float& ambientOcclusion,
                                 const GPU::Float& roughness)
{
    return skinSpecularOcclusionOf(nDotV, ambientOcclusion, roughness);
}

float skinCavity(float cavity, float strength)
{
    return skinCavityOf(cavity, strength);
}

GPU::Float skinCavity(const GPU::Float& cavity, const GPU::Float& strength)
{
    return skinCavityOf(cavity, strength);
}
} // namespace EACPModels::Blocks
