#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/GPU/GPU.h>

namespace ConservatoryDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// Everything the renderer has that the palm house uses, for the tier: temporal
// antialiasing, auto-exposure under a compensation that keeps it dusk, a
// blue-hour grade, bloom round the lanterns, soft shadows, multiscatter
// specular, parallax, light shafts from the sky through the glazing, a thin
// haze and a depth of field whose focus the view sets. Ray-traced
// reflections, shadows, occlusion and one-bounce global illumination come on
// at the Balanced ray tracing profile, or a phone's at Reduced.
RenderOptions makeConservatoryOptions(DeviceQuality quality);

// What an automatic render resolution draws at most: the quality's budget, or
// about 1600 x 900 while ray traced lighting takes most of the frame.
double conservatoryPixelBudget(DeviceQuality quality, bool rayTraced);

// The sky the glass looks out on, its afterglow behind the doorway.
EnvironmentLighting makeConservatorySky();
} // namespace ConservatoryDemo
