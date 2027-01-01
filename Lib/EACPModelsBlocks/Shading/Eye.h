#pragma once

#include "../Common.h"

// What the cornea does to the iris behind it: it shifts where the iris is seen
// and gathers the light on the side away from the lamp, and the iris ends in a
// soft dark ring. Each function is here on the CPU and for a shader, from the
// same arithmetic.
//
// Positions are texture coordinates from the iris's centre. Directions are
// unit, away from the surface, in the eye's tangent frame: x along +u, y along
// +v and z out of the eye.
namespace EACPModels::Blocks
{
template <typename Scalar>
struct IrisShapeTerms final
{
    // In texture-coordinate units.
    Scalar radius;
    // From the cornea down to the iris, in iris radii: about 3 mm over 6 mm.
    Scalar chamberDepth;
    // The cornea and the fluid behind it, taken as one.
    Scalar indexOfRefraction;
    // How far past the iris's edge its effects take to fade, in iris radii.
    Scalar edgeWidth;
};

using IrisShape = IrisShapeTerms<float>;
using IrisShapeValues = IrisShapeTerms<GPU::Float>;

inline constexpr auto defaultIrisShape = IrisShape {0.15f, 0.5f, 1.336f, 0.15f};

// What to add to a texture coordinate to read the iris where the refracted view
// ray meets it, the cornea taken as flat there: away from the viewer by
//     chamberDepth tan(asin(sin(view angle) / indexOfRefraction))
// iris radii. Nothing straight on, and bounded at grazing angles. It may point
// past the iris's edge.
Vec2 irisRefraction(const IrisShape& shape,
                    const Vec2& fromCentre,
                    const Vec3& view);
GPU::Float2 irisRefraction(const IrisShapeValues& shape,
                           const GPU::Float2& fromCentre,
                           const GPU::Float3& view);

// The dark ring around the iris, in texture-coordinate units. The ring is
// darkest at `radius` and fades over `width` on either side; `strength`, 0 to 1,
// is the share of the light it takes there.
template <typename Scalar>
struct LimbalRingTerms final
{
    Scalar radius;
    Scalar width;
    Scalar strength;
};

using LimbalRing = LimbalRingTerms<float>;
using LimbalRingValues = LimbalRingTerms<GPU::Float>;

inline constexpr auto defaultLimbalRing = LimbalRing {0.15f, 0.03f, 0.6f};

// What the ring leaves of the colour, 0 to 1. `distance` is from the iris's
// centre, after the refraction's offset for a ring that lies on the iris.
float limbalDarkening(const LimbalRing& ring, float distance);
GPU::Float limbalDarkening(const LimbalRingValues& ring, const GPU::Float& distance);

inline constexpr auto defaultIrisCausticStrength = 0.5f;

// What to multiply the iris's diffuse light by: a ramp across it that is
// brightest opposite the light, by up to `strength`, 0 to 1, and as much darker
// next to it, so it averages 1 over the iris. 1 past the iris's edge.
float irisCaustic(const IrisShape& shape,
                  const Vec2& fromCentre,
                  const Vec3& light,
                  float strength = defaultIrisCausticStrength);
GPU::Float irisCaustic(const IrisShapeValues& shape,
                       const GPU::Float2& fromCentre,
                       const GPU::Float3& light,
                       const GPU::Float& strength);
} // namespace EACPModels::Blocks
