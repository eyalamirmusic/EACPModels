#pragma once

#include "GpuModel.h"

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
} // namespace EACPModels::Render
