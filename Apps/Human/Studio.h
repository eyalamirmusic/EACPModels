#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

namespace HumanDemo
{
using namespace EACPModels;

// A round studio whose floor curves up into its wall and its wall into its ceiling, so
// every way the camera looks there is a soft backdrop, with a faint metre grid to judge
// the feet by.
Model makeStudio();

// What the studio's walls and ceiling send back: even, and brighter from above.
HdrImage makeStudioBounce();

enum class LightPlan
{
    Body,
    Face
};

// Someone who stands at a place on the ground, lit as for a portrait: a large soft
// key 40 degrees to their right and a little above their eyes, a weaker fill from
// their left, a small light for the eyes and a rim light from behind. The lights go
// along with them, as on a film set, so they look the same wherever they walk. The
// face's plan brings them closer and fits the shadow map to the head and shoulders.
// Shadows are soft at full quality only.
Vector<PunctualLight> studioLights(const Footing& subject,
                                   LightPlan plan,
                                   Render::DeviceQuality quality);

Render::RenderOptions studioOptions(Render::DeviceQuality quality);
} // namespace HumanDemo
