#pragma once

#include <EACPModels/Shadows/ShadowMaths.h>
#include <EACPModelsBlocks/Shadows/ShadowMap.h>

namespace EACPModels::Render
{
// The filter the cascades and the spot lights are read with, fixed in
// PbrShader: Taps9, a 3x3 grid ShadowSettings::filterStep texels apart.
inline constexpr auto pbrShadowFilter = Blocks::ShadowFilter::Taps9;
} // namespace EACPModels::Render

namespace EACPModels::Render::ShadowRecords
{
// The per-frame shadow buffer PbrShader reads, in float4 records:
//   header              (cascade count, normal offset in texels,
//                        cascade filter radius in uv, spot filter radius in uv)
//   cameraForward       the view direction in xyz, the cascades' depth axis
//   cascadeFarDistances where each cascade's slice ends; unused ones huge
//   cascadeTexelSizes   each cascade's texel in world units
//   cascadeMatrices     4 columns per cascade
//   spotMatrices        4 columns per spot layer
//   spotTexelFactors    per spot layer, 2 tan(fov / 2) / map size: a texel's
//                       world size per unit of distance from the light
//   spotSoftShadows     one per spot layer: (near, far, the light's size, 0),
//                       a size above 0 reading it as a soft shadow
//   pointParameters     (near, far, 2 / map size, filter step in texels)
//   lightSlots          one per light: (ShadowKind, layer)
inline constexpr unsigned header = 0;
inline constexpr unsigned cameraForward = 1;
inline constexpr unsigned cascadeFarDistances = 2;
inline constexpr unsigned cascadeTexelSizes = 3;
inline constexpr unsigned cascadeMatrices = 4;
inline constexpr unsigned spotMatrices = cascadeMatrices + 4 * maxShadowCascades;
inline constexpr unsigned spotTexelFactors = spotMatrices + 4 * maxSpotShadows;
inline constexpr unsigned spotSoftShadows = spotTexelFactors + 1;
inline constexpr unsigned pointParameters = spotSoftShadows + maxSpotShadows;
inline constexpr unsigned lightSlots = pointParameters + 1;

static_assert(maxShadowCascades == 4 && maxSpotShadows == 4,
              "the per-cascade and per-layer records hold four values");

inline constexpr float unusedCascadeDistance = 3.0e38f;
} // namespace EACPModels::Render::ShadowRecords
