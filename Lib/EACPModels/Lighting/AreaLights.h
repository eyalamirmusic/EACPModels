#pragma once

#include "../Common.h"

namespace EACPModels
{
struct PunctualLight;

// Rectangular area lights through linearly transformed cosines (Heitz,
// Dupuy, Hill and Neubelt, "Real-Time Polygonal-Light Shading with Linearly
// Transformed Cosines", 2016): GGX reflection of a polygon is a clamped
// cosine's, seen through a 3x3 matrix fitted per (roughness, view angle).

constexpr int ltcTableSize = 64;
constexpr int ltcTableTexels = ltcTableSize * ltcTableSize;

// Texel (column, row) is at index row * ltcTableSize + column: the column is
// glTF's perceptual roughness and the row sqrt(1 - n . v), both over [0, 1]
// at texel centres. ltcInverseMatrices holds four values a texel, (a, b, c,
// d) of the inverse matrix [[a, 0, c], [0, 1, 0], [b, 0, d]] (rows), in the
// frame whose x is the view direction projected onto the surface and z the
// normal; ltcMagnitudes two, the fitted GGX lobe's norm and its Fresnel
// share, so the reflectance is f0 * x + (1 - f0) * y.
extern const Array<float, ltcTableTexels * 4> ltcInverseMatrices;
extern const Array<float, ltcTableTexels * 2> ltcMagnitudes;

struct LtcFit
{
    Vec4 inverse;
    Vec2 magnitude;
};

// The tables bilinearly filtered at (roughness, n . v).
LtcFit ltcFitAt(float roughness, float nDotV);

// The four corners of a rect light in order around its edge, wound so that
// the light faces the way it travels.
Array<Vec3, 4> rectLightCorners(const PunctualLight& light);

// The clamped cosine's integral over the polygon `corners`, as seen from
// `position` with surface `normal` and towards `view`, through `inverse` (the
// identity (1, 0, 0, 1) for a Lambertian surface): 1 for a polygon covering
// the hemisphere, 0 behind the light or below the horizon. The light's
// radiance times this is the reflected radiance.
float ltcPolygonIntegral(const Vec3& normal,
                         const Vec3& view,
                         const Vec3& position,
                         const Array<Vec3, 4>& corners,
                         const Vec4& inverse);
} // namespace EACPModels
