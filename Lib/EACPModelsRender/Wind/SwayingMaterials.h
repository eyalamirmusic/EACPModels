#pragma once

#include "../GpuModel.h"

#include <string_view>

namespace EACPModels::Render
{
// Lets RenderOptions::wind move everything drawn with the materials of these
// names. Their meshes hold (sway, phase) in TEXCOORD_1, both 0 to 1 (see
// Blocks::Wind), which most models use for something else: hence by name.
//
// The tracer keeps them at rest, and knows nothing of a cut-out leaf's shape,
// so they no longer stop its shadow and occlusion rays, which would flicker
// over the moving leaves: the shadow maps, which follow the wind, cast their
// shadows. Reflections still show them, at rest.
//
// Call it before the model is first drawn.
void letSway(GpuModel& gpuModel,
             const Model& model,
             std::initializer_list<std::string_view> materialNames);
} // namespace EACPModels::Render
