#pragma once

#include "../Common.h"

// What light does in skin: how far it spreads under the surface, the kernel of
// a separable blur that spreads it so, the two-lobed shine of its oily layer,
// and how much comes out of the far side of a thin part. Each function is here
// on the CPU and for a shader, from the same arithmetic. Lengths are in metres,
// so a model in other units scales its radii to match.
namespace EACPModels::Blocks
{
// The light that leaves the surface at a distance from where it went in:
// Burley's normalized diffusion, per channel,
//     R(r) = (exp(-r / d) + exp(-r / 3d)) / (8 pi d r),
// which integrates to 1 over the plane. d, the shape distance, is not the
// radius below but that radius over Christensen and Burley's fit for it,
//     d = scatterRadius / (3.5 + 100 (surfaceAlbedo - 0.33)^4).
struct SkinProfile final
{
    // The diffuse mean free path along the surface: 1 / sigma_tr, the distance
    // over which the diffusing light falls by e. Not the single-scattering mean
    // free path 1 / sigma_t', which is shorter and has another fit, and not d,
    // which is about 3.5 times shorter. A starting point to tune by eye.
    Vec3 scatterRadius {0.00367f, 0.00137f, 0.00068f};

    // The albedo the radius was measured with. It only shapes the profile; the
    // skin's colour still multiplies the spread light.
    Vec3 surfaceAlbedo {0.44f, 0.22f, 0.13f};
};

// The d of each channel, at least a micrometre, which a zero radius gives. The
// shader functions take it as an argument: a uniform set from this.
Vec3 skinShapeDistance(const SkinProfile& profile);

// R at `distance`, per square metre. It has no bound at 0, so nearer than a
// thousandth of d it stays at its value there.
Vec3 skinDiffusion(float distance, const Vec3& shapeDistance);
GPU::Float3 skinDiffusion(const GPU::Float& distance,
                          const GPU::Float3& shapeDistance);

struct SkinKernelTap final
{
    // Along the blur's axis, in metres on the surface.
    float offset = 0.f;
    Vec3 weight;
};

// The taps of one pass of a separable blur, from one end to the other, closer
// together near the middle. A tap weighs the share of the light that lands in
// its stretch of the axis whatever the distance across it, so one pass is exact
// for a straight edge; both passes together only approximate the round profile,
// as the profile is not separable. Each channel's weights sum to 1. An even
// sampleCount is rounded up to have a middle tap; `reach` is where the last
// taps are, in scatter radii of the widest channel.
Vector<SkinKernelTap>
    skinBlurKernel(const SkinProfile& profile, int sampleCount, float reach = 3.f);

// The share of the light entering one side of a slab, lit evenly, that comes
// out of the other `thickness` metres away: the profile integrated over the
// plane that far off, 0.25 exp(-t / d) + 0.75 exp(-t / 3d). 1 at no thickness.
// The caller multiplies it by the light on the far side and the skin's colour.
Vec3 skinTransmission(float thickness, const Vec3& shapeDistance);
GPU::Float3 skinTransmission(const GPU::Float& thickness,
                             const GPU::Float3& shapeDistance);

// Two GGX lobes whose roughnesses are the surface's times these, kept between
// skinMinimumRoughness and 1.
template <typename Scalar>
struct SkinSpecularTerms final
{
    Scalar tightRoughness;
    Scalar broadRoughness;
    // The tight lobe's share; the broad one has the rest.
    Scalar tightShare;
    // F0.
    Scalar reflectance;
};

using SkinSpecular = SkinSpecularTerms<float>;
using SkinSpecularValues = SkinSpecularTerms<GPU::Float>;

inline constexpr auto defaultSkinSpecular =
    SkinSpecular {0.75f, 1.3f, 0.85f, 0.028f};

inline constexpr auto skinMinimumRoughness = 0.045f;

struct SkinSpecularAngles final
{
    float nDotL = 0.f;
    float nDotV = 0.f;
    float nDotH = 0.f;
    float vDotH = 0.f;
};

struct SkinSpecularAngleValues final
{
    GPU::Float nDotL;
    GPU::Float nDotV;
    GPU::Float nDotH;
    GPU::Float vDotH;
};

// The BRDF, D V F with Schlick's Fresnel: the caller multiplies by the light and
// by max(n.l, 0). `roughness` is glTF's perceptual one.
float skinSpecular(const SkinSpecular& specular,
                   const SkinSpecularAngles& angles,
                   float roughness);
GPU::Float skinSpecular(const SkinSpecularValues& specular,
                        const SkinSpecularAngleValues& angles,
                        const GPU::Float& roughness);

// Lagarde's fit of how much of the specular cone an ambient occlusion (1 is
// open) leaves, for light from the surroundings.
float skinSpecularOcclusion(float nDotV, float ambientOcclusion, float roughness);
GPU::Float skinSpecularOcclusion(const GPU::Float& nDotV,
                                 const GPU::Float& ambientOcclusion,
                                 const GPU::Float& roughness);

// What pores and creases too small for the occlusion leave of the specular, from
// a cavity map's value (1 is flat skin) and how strongly it counts, 0 to 1.
float skinCavity(float cavity, float strength);
GPU::Float skinCavity(const GPU::Float& cavity, const GPU::Float& strength);
} // namespace EACPModels::Blocks
