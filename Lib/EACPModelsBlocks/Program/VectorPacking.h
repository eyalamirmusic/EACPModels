#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
inline Vec4 withW(const Vec3& value, float w)
{
    return {value.x, value.y, value.z, w};
}

inline Vec4 rowOf(const Mat4& matrix, int row)
{
    return {
        matrix.at(0, row), matrix.at(1, row), matrix.at(2, row), matrix.at(3, row)};
}
} // namespace EACPModels::Blocks
