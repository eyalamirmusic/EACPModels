#pragma once

#include "GpuModel.h"

#include <optional>

namespace EACPModels::Render
{
inline void setColumn(Array<float, 16>& matrix, int column, const Vec4& value)
{
    for (int row = 0; row < 4; ++row)
        matrix[column * 4 + row] = value[row];
}

inline float texCoordSet(const GpuTextureSlot& slot)
{
    return slot.texCoord == 1 ? 1.f : 0.f;
}

inline bool isHashedHair(const SurfaceSettings& surface)
{
    return surface.model == SurfaceModel::Hair
           && surface.hairAlpha == HairAlpha::Hashed;
}

// HairShading::isCutAway's step: 0 where the plain cutoff cuts the surface out,
// otherwise one more than the frame its thresholds are for, which repeat after
// as many frames as Blocks::hairResolvedAlphaThreshold's do.
inline float hairAlphaStep(const SurfaceSettings& surface,
                           std::optional<int> temporalFrame)
{
    constexpr auto frames = 1024;
    return isHashedHair(surface) && temporalFrame.has_value()
               ? static_cast<float>(*temporalFrame % frames + 1)
               : 0.f;
}
} // namespace EACPModels::Render
