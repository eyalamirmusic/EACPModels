#pragma once

#include "../Common.h"

#include <cstdint>

// Light on hair drawn as cards: the three paths it takes through a strand, the
// light that arrives by way of other strands, and a threshold that turns a
// card's alpha into coverage without sorting. Each function is here on the CPU
// and for a shader, from the same arithmetic.
//
// The strands are Karis's ("Physically Based Hair Shading in Unreal", SIGGRAPH
// 2016), an approximation of Marschner's model and its successors.
namespace EACPModels::Blocks
{
// Where the view and the light are around a strand, which needs no normal.
template <typename Scalar>
struct HairAngleTerms final
{
    // Out of the plane across the strand, positive towards its tip.
    Scalar sinLight;
    Scalar sinView;
    // Between the two around the strand: 1 has the light behind the viewer,
    // -1 has it behind the hair.
    Scalar cosAround;
};

using HairAngles = HairAngleTerms<float>;
using HairAngleValues = HairAngleTerms<GPU::Float>;

// From unit vectors: along the strand from root to tip, to the viewer and to
// the light.
HairAngles hairAngles(const Vec3& tangent, const Vec3& view, const Vec3& light);
HairAngleValues hairAngles(const GPU::Float3& tangent,
                           const GPU::Float3& view,
                           const GPU::Float3& light);

struct HairSurface final
{
    Vec3 colour {0.25f, 0.13f, 0.06f};

    // Perceptual, kept between hairMinimumRoughness and 1.
    float roughness = 0.35f;

    // How far the cuticle's scales tilt, in radians. A positive one turns R
    // towards the root by twice the tilt, and TT and TRT towards the tip by one
    // and four times it. These are directions: on a head, where the strands
    // curve, R's highlight then sits nearer the tips than TRT's.
    float cuticleShift = 0.05f;
};

struct HairSurfaceValues final
{
    GPU::Float3 colour;
    GPU::Float roughness;
    GPU::Float cuticleShift;
};

inline constexpr auto hairMinimumRoughness = 0.1f;

// The light reflected off the strand (R, white), through it (TT) and back from
// its far side (TRT), the last two tinted on the way.
//
// The strand's cosine is already in them: the caller multiplies by the light
// and its shadow alone, not by n.l. Over the sphere of lights they add up to no
// more than the light there is, except that hair of a colour over about 0.9 at a
// grazing view gains up to a tenth, from Karis's approximations.
struct HairLobes final
{
    float r = 0.f;
    Vec3 tt;
    Vec3 trt;
};

struct HairLobeValues final
{
    GPU::Float r;
    GPU::Float3 tt;
    GPU::Float3 trt;
};

HairLobes hairLobes(const HairSurface& surface, const HairAngles& angles);
HairLobeValues hairLobes(const HairSurfaceValues& surface,
                         const HairAngleValues& angles);

// WithoutTrt leaves TRT out of the shader, for phones and the web.
enum class HairLobeSet
{
    All,
    WithoutTrt
};

// The lobes' sum.
Vec3 hairSpecular(const HairSurface& surface,
                  const HairAngles& angles,
                  HairLobeSet lobes = HairLobeSet::All);
GPU::Float3 hairSpecular(const HairSurfaceValues& surface,
                         const HairAngleValues& angles,
                         HairLobeSet lobes = HairLobeSet::All);

// The light that arrives after other strands scattered it: a look rather than
// physics, added to the lobes and used as they are. `shadow` is the light's, 1
// in the open; the deeper the hair, the more the light takes its colour. Over
// the sphere it adds up to the colour's square root, on top of the lobes.
Vec3 hairScattering(const Vec3& colour, const HairAngles& angles, float shadow);
GPU::Float3 hairScattering(const GPU::Float3& colour,
                           const HairAngleValues& angles,
                           const GPU::Float& shadow);

// An alpha threshold, above 0 and at most 1, for Wyman and McGuire's hashed
// alpha testing: discard where alpha is below it, and as many pixels are left as
// the alpha says. The noise is fixed to objectPosition, so it stays on the hair
// as the camera moves, in grains about a pixel wide; `pixelSize` is the
// distance between neighbouring pixels in the units of objectPosition.
//
// `frame` moves every threshold on by the same step: a temporal resolve over
// successive frames averages to the alpha. Leave it at 0 without one.
float hairAlphaThreshold(const Vec3& objectPosition,
                         float pixelSize,
                         std::uint32_t frame = 0);
GPU::Float hairAlphaThreshold(const GPU::Float3& objectPosition,
                              const GPU::Float& pixelSize,
                              const GPU::UInt& frame);

// The pixelSize, from derivatives: in a fragment shader only, and outside any
// branch.
GPU::Float hairPixelSize(const GPU::Float3& objectPosition);

// The threshold for a temporal resolve that holds its history to what the pixels
// around it show, as TemporalAntialiasing does. hairAlphaThreshold's grains can
// leave all of them bare by chance, and the resolve then forgets the strand;
// these are spread evenly over any 3 x 3 pixels (Jimenez's interleaved gradient
// noise), so sparse hair stays as dense as its alpha says.
//
// `pixel` is the fragment's coordinate and `distance` its own from the camera,
// in any unit: cards that lie over one another get thresholds of their own.
float hairResolvedAlphaThreshold(const Vec2& pixel,
                                 float distance,
                                 std::uint32_t frame);
GPU::Float hairResolvedAlphaThreshold(const GPU::Float2& pixel,
                                      const GPU::Float& distance,
                                      const GPU::UInt& frame);
} // namespace EACPModels::Blocks
