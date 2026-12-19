#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// One triangle covering the target: what a full-screen pass draws.
struct FullscreenCornerVertex final
{
    Vec2 position;
};

inline constexpr FullscreenCornerVertex fullscreenCorners[3] = {
    {{-1.f, -1.f}}, {{3.f, -1.f}}, {{-1.f, 3.f}}};
} // namespace EACPModels::Blocks
