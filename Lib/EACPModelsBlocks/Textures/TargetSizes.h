#pragma once

#include "../Common.h"

#include <optional>

namespace EACPModels::Blocks
{
inline bool
    hasSize(const std::optional<GPU::Texture>& texture, int width, int height)
{
    return texture.has_value() && texture->isValid() && texture->width() == width
           && texture->height() == height;
}
} // namespace EACPModels::Blocks
