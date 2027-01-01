#pragma once

#include "LayeredShading.h"

#include <EACPModels/Lighting/ShadingTables.h>
#include <eacp/GPU/GPU.h>

// How PbrShader spreads skin's diffuse light without a blur pass: through
// skinWrappedLight's table, a colour channel at a time. Header-only, for the
// shader tool. Shape distances are BurleyDiffusion.h's d in world units.
namespace EACPModels::Render::SkinShading
{
using namespace eacp::GPU;

// A radius of 6 mm: an ear's rim and the wings of the nose are about as tight
// as skin gets before light crosses it rather than wraps around it.
inline constexpr auto tightestCurvaturePerMetre = 1.f / 0.006f;

// Bumps smaller than this, about as wide as the detail map's pores, are
// blurred away by skin whose d is longer.
inline constexpr auto detailSizeInMetres = 0.0005f;

// How far past its own edge the light reaches, in d, give or take.
inline constexpr auto reachInShapeDistances = 3.f;

// skinWrapAt in the shader.
template <typename Buffer>
Float wrappedLight(const Buffer& tables,
                   const Float& nDotL,
                   const Float& scaledCurvature)
{
    constexpr auto columns = static_cast<float>(ShadingTables::skinWrapColumns);
    constexpr auto rows = static_cast<float>(ShadingTables::skinWrapRows);

    auto u = (clamp(nDotL, -1.f, 1.f) * 0.5f + 0.5f) * columns;
    auto v = sqrt(clamp(scaledCurvature, 0.f, 1.f)) * rows;
    auto column = min(floor(u), columns - 1.f);
    auto row = min(floor(v), rows - 1.f);
    auto across = u - column;

    auto cell = tables.read4(toUInt(row * columns + column
                                    + static_cast<float>(ShadingTables::skinWrap)));
    auto low = mix(cell.x(), cell.y(), across);
    auto high = mix(cell.z(), cell.w(), across);
    return mix(low, high, v - row);
}

template <typename Buffer>
Float3 wrappedLight(const Buffer& tables,
                    const Float3& nDotL,
                    const Float3& scaledCurvature)
{
    return float3(wrappedLight(tables, nDotL.x(), scaledCurvature.x()),
                  wrappedLight(tables, nDotL.y(), scaledCurvature.y()),
                  wrappedLight(tables, nDotL.z(), scaledCurvature.z()));
}

// How much of what is as small as the pores each channel blurs away, 0 to 1.
inline Float3 blurredShare(const Float3& shapeDistance, const Float& unitsPerMetre)
{
    return shapeDistance / (shapeDistance + unitsPerMetre * detailSizeInMetres);
}

// A shadow's partly lit rim, lightened as far as each channel spreads light
// into it. Fully lit and fully dark stay as they are.
inline Float3 softenedShadow(const Float& visibility, const Float3& share)
{
    auto rim = visibility * (1.f - visibility);
    return share * rim + float3(visibility, visibility, visibility);
}

// A rectangle's light: each channel's clamped cosine integral over it, plus
// what the table adds to a light of the same strength in the middle of it. That
// is exact for a small light, and leaves a flat surface's light as it was.
template <typename Buffer>
Float3 wrappedRectLight(const Buffer& tables,
                        const Float3& irradianceVector,
                        const Array<Float3, 3>& normals,
                        const Float3& scaledCurvature)
{
    auto strength = length(irradianceVector);
    auto towards = irradianceVector / max(strength, 1e-6f);
    auto cosines = float3(dot(normals[0], towards),
                          dot(normals[1], towards),
                          dot(normals[2], towards));
    auto flat = max((cosines + strength) * (strength / (strength + 1.f)), 0.f);
    auto wrapped = wrappedLight(tables, cosines, scaledCurvature);
    return max(flat + (wrapped - max(cosines, 0.f)) * strength, 0.f);
}
} // namespace EACPModels::Render::SkinShading
