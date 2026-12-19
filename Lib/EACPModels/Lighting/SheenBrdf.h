#pragma once

#include "../Common.h"

namespace EACPModels
{
// KHR_materials_sheen's BRDF: the Charlie distribution (Estevez and Kulla,
// "Production Friendly Microfacet Sheen BRDF") with Ashikhmin's visibility,
// roughness being the sheen's perceptual roughness (alpha = roughness^2).

float charlieDistribution(float nDotH, float roughness);

// V = 1 / (4 (n . l + n . v - (n . l)(n . v))).
float sheenVisibility(float nDotL, float nDotV);

// The sheen lobe's directional albedo with a white sheen colour: the share of
// light from the view direction the layer reflects, which the base beneath
// loses (the spec's albedo scaling, 1 - max(sheen colour) * E).
float sheenDirectionalAlbedo(float nDotV, float roughness, int sampleCount = 512);
} // namespace EACPModels
