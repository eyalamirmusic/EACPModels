#pragma once

#include "AreaLights.h"

namespace EACPModels
{
// The tables a PBR shader reads with no texture slot to spare, packed as
// float4 records for one storage buffer. The first two are ltcTableSize squares
// indexed row * ltcTableSize + column, column glTF's perceptual roughness and
// row sqrt(1 - n . v):
//   [0, ltcTableTexels)                    ltcInverseMatrices
//   [ltcTableTexels, 2 * ltcTableTexels)   (LTC norm, LTC Fresnel share,
//                                           sheen albedo at the sheen's
//                                           roughness, 0)
// The third, from skinWrap, is skinWrappedLight for one colour channel, in cells
// indexed row * skinWrapColumns + column. A cell holds its own corners, so one
// read filters bilinearly: (left low, right low, left high, right high), right
// being the greater n . l and high the greater curvature. A point is at
//   column  (n . l * 0.5 + 0.5) * skinWrapColumns
//   row     sqrt(min(scaledCurvature, 1)) * skinWrapRows
// whose whole part, at most the count - 1, is the cell and the rest the blend.
namespace ShadingTables
{
inline constexpr int skinWrapColumns = 32;
inline constexpr int skinWrapRows = 16;

inline constexpr int inverseMatrices = 0;
inline constexpr int magnitudes = ltcTableTexels;
inline constexpr int skinWrap = 2 * ltcTableTexels;
inline constexpr int recordCount = skinWrap + skinWrapColumns * skinWrapRows;
} // namespace ShadingTables

// recordCount * 4 floats; made once and kept.
const Vector<float>& shadingTableRecords();

// The diffuse light, in place of max(n . l, 0), on a sphere whose surface
// spreads light by Burley's profile (BurleyDiffusion.h): Penner's pre-integrated
// skin, but integrated over the sphere rather than a ring, so no light is gained
// or lost. `scaledCurvature` is the channel's shape distance d over the sphere's
// radius, both in one unit. The channels differ only in d, so this one function
// serves each of them, for any skin. Negative curvature counts as flat.
float skinWrappedLight(float nDotL, float scaledCurvature, int sampleCount = 2048);

// The same from the table, as a shader reads it, within skinWrapTableError.
// Curvature past 1, a radius shorter than d, stays at its value there.
float skinWrapAt(float nDotL, float scaledCurvature);

inline constexpr float skinWrapTableError = 0.005f;
} // namespace EACPModels
