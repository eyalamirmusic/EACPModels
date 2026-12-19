#pragma once

#include "AreaLights.h"

namespace EACPModels
{
// The tables a PBR shader reads with no texture slot to spare, packed as
// float4 records for one storage buffer, each a ltcTableSize square indexed
// row * ltcTableSize + column, column glTF's perceptual roughness and row
// sqrt(1 - n . v):
//   [0, ltcTableTexels)                    ltcInverseMatrices
//   [ltcTableTexels, 2 * ltcTableTexels)   (LTC norm, LTC Fresnel share,
//                                           sheen albedo at the sheen's
//                                           roughness, 0)
namespace ShadingTables
{
inline constexpr int inverseMatrices = 0;
inline constexpr int magnitudes = ltcTableTexels;
inline constexpr int recordCount = 2 * ltcTableTexels;
} // namespace ShadingTables

// recordCount * 4 floats; made once and kept.
const Vector<float>& shadingTableRecords();
} // namespace EACPModels
