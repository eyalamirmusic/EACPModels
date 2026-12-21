#pragma once

#include "../Program/ComposedProgram.h"

// Shading terms as functions of shader values, called from a game's define().
// None reads a uniform of its own or makes a constant, so each works on
// uniforms, varyings and computed values alike, and none needs the program;
// every parameter that tunes a look is an argument, so nothing here carries a
// game's colours. Linear colour in, linear colour out, except the tone curves,
// which map linear light to what the drawable shows.
namespace EACPModels::Blocks::Shading
{
using GPU::Float;
using GPU::Float3;

// max(n.l, 0).
Float lambert(const Float3& normal, const Float3& towardLight);

// Light wrapped past the terminator by `wrap` (0 is lambert, 1 lights half
// the back): soft things such as clouds and fur.
Float wrappedDiffuse(const Float3& normal,
                     const Float3& towardLight,
                     const Float& wrap);

// Blinn-Phong with one 0..1 gloss: the exponent runs from 12 (matte) to 102,
// and the lobe is scaled by gloss so a matte surface has none.
Float glossySpecular(const Float3& normal,
                     const Float3& towardLight,
                     const Float3& towardEye,
                     const Float& gloss);

// A fresnel-like edge, cubed, stronger where the normal faces rimDirection
// (a quarter of it facing away).
Float rimLight(const Float3& normal,
               const Float3& towardEye,
               const Float3& rimDirection);

// The sky's colour above, the ground's below, blended by the normal's height.
Float3 hemisphereAmbient(const Float3& normal,
                         const Float3& skyColour,
                         const Float3& groundColour);

// A sky by elevation: horizon to sky over the first fifth above the horizon,
// then to zenith; below the horizon stays at the horizon colour.
Float3 gradientSky(const Float3& direction,
                   const Float3& horizonColour,
                   const Float3& skyColour,
                   const Float3& zenithColour);

// A broad glow and a tight disc around the sun's direction, 0 away from it.
Float sunGlow(const Float3& direction, const Float3& towardSun);

// Exponential fog that starts `start` units from the eye.
Float distanceFog(const Float3& eye,
                  const Float3& world,
                  const Float& start,
                  const Float& density);

// Thins exponentially with height above y = 0.
Float heightFalloff(const Float3& world, const Float& falloff);

// Exponential height fog integrated from `start` units out along the ray
// from eye to world: `density` at baseHeight and below, thinning by
// exp(-falloff * height above it). The share of the colour it replaces, as
// Blocks::hazeAmount works out on the CPU.
Float hazeAmount(const Float3& eye,
                 const Float3& world,
                 const Float& start,
                 const Float& density,
                 const Float& falloff,
                 const Float& baseHeight);

// A soft shoulder above `shoulder` that approaches 1 instead of clipping.
Float3 softShoulder(const Float3& linear, const Float& shoulder);
Float3 softShoulder(const Float3& linear, float shoulder);

// A power-law encode, for a drawable that is not sRGB: pow(x, 1 / gamma).
Float3 gammaEncode(const Float3& linear, const Float& gamma);
Float3 gammaEncode(const Float3& linear, float gamma);

// The piecewise sRGB transfer function, exact.
Float3 srgbEncode(const Float3& linear);

// Khronos PBR Neutral and Stephen Hill's ACES fit, as eacp-models-render's
// tonemap pass draws them, output still linear.
Float3 khronosPbrNeutral(const Float3& linear);
Float3 acesFitted(const Float3& linear);

// EACPModels::antialiasedRoughness on the GPU: glTF's perceptual
// roughness widened by how much the unit `normal` changes across the pixel,
// from its screen-space derivatives, so the fragment stage only, in uniform
// control flow. variance 0 (or threshold 0) returns the roughness unchanged.
Float antialiasedRoughness(const Float& perceptualRoughness,
                           const Float3& normal,
                           const Float& variance,
                           const Float& threshold);

// EACPModels::compressForResolve and expandAfterResolve on the GPU: what
// a pass writes into a multisampled HDR target so that its resolve averages
// close to how the tonemap will show it, and how a pass reading the resolved
// target gets the radiance back. weight 0 leaves the colour unchanged.
Float3 compressForResolve(const Float3& radiance, const Float& weight);
Float3 expandAfterResolve(const Float3& stored, const Float& weight);

// A tangent-space normal from a normal map's texel, -1..1. A two-channel map
// (BC5, which samples with a blue of 0) has its z rebuilt from x and y; a
// three-channel one keeps its own, since no unit tangent normal points to
// z = -1.
Float3 decodeTangentNormal(const GPU::Float4& texel);

// Value noise in 0..1 on a unit lattice, smoothstep-blended. valueNoise hashes
// with a sine; quickValueNoise with multiplies (a different pattern, cheaper
// where sines are dear).
Float valueNoise(const Float3& position);
Float quickValueNoise(const Float3& position);

// What shadeStylised lights: a surface's colour, its unit normal, where it
// is, how lit by the key light (1, or a shadow's 0..1), its wrap and gloss.
struct StylisedSurface final
{
    Float3 albedo;
    Float3 normal;
    Float3 world;
    Float keyVisibility;
    Float wrap;
    Float gloss;
};

// The key, fill, and rim lights shadeStylised adds up; all directions point
// toward the light, all colours linear.
struct StylisedLightValues final
{
    Float3 towardKey;
    Float3 keyColour;
    Float3 skyAmbient;
    Float3 groundAmbient;
    Float3 rimDirection;
    Float3 rimColour;
    Float specularStrength;
    Float rimStrength;
};

// Wrapped key light (shadowed) plus hemisphere ambient on the albedo, key
// specular, and a rim softened by the wrap: a soft, toy-like look.
Float3 shadeStylised(const StylisedLightValues& light,
                     const Float3& eye,
                     const StylisedSurface& surface);
} // namespace EACPModels::Blocks::Shading
