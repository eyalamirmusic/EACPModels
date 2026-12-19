#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
inline GPU::Float luminanceOf(const GPU::Float3& colour)
{
    return colour.x() * 0.2126f + colour.y() * 0.7152f + colour.z() * 0.0722f;
}

inline GPU::TextureSampling smoothClamped()
{
    return {GPU::TextureFilter::Linear, GPU::TextureAddressMode::Clamp};
}
} // namespace EACPModels::Blocks
