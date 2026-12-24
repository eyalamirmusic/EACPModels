#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/GPU/GPU.h>

namespace VaultDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// How much the vault asks of the device: at Reduced, the same scene, lights
// and materials, with smaller shadow maps, a shorter bloom chain and no
// per-sample shading.
using VaultQuality = DeviceQuality;

// Everything the renderer has that the vault uses, for the tier: temporal
// antialiasing, auto-exposure with an exposure compensation and colour
// grading for a night look, bloom round the neon and the lit panel, shadows
// (soft spot shadows from each light's radius), multiscatter specular.
// The rect lights, the layered materials and the anisotropic, block-compressed
// textures come with the asset.
RenderOptions makeVaultOptions(VaultQuality quality);

// The ray-traced effects: reflections on the marble and the vitrine,
// ray-traced shadows (the two rect lights', which have no map, and a spot's)
// and ambient occlusion at the tier's ray tracing tier (Reduced traces a
// quarter of the pixels), a faint haze for light shafts under the first
// spot (the sculpture's), and a gentle depth of field whose focus the view
// sets on the exhibit it looks at.
void enableRayTracedEffects(RenderOptions& options, VaultQuality quality);

// The same options with what carries state from one frame to the next
// (temporal antialiasing and auto-exposure) off, the exposure fixed at what
// auto-exposure settles on in the vault and no depth of field, which needs a
// focus: what a still, such as a golden image, is drawn with. The traced
// effects' denoisers still settle over a few frames.
RenderOptions makeStillVaultOptions(VaultQuality quality);

// The night the vault sits in, which it has no window onto: a dim moonlit
// sky that only metal and glass reflect, and only without the reflection
// probe, the vault's own lights carrying the picture.
EnvironmentLighting makeVaultEnvironment(const EnvironmentSettings& settings = {});

// The inner faces of the room's walls, floor and ceiling: Assets/src/Vault.py's
// ROOM_HALF_X, ROOM_HALF_Y and ROOM_HEIGHT, with glTF's Y up.
Bounds vaultRoom();

// The room as its marble, brass and glass reflect it, seen from high above the
// vitrine: lower down the exhibits hide more of the walls, and the floor shows
// them where they are not. The faces are fine enough for the neon letters, and
// the clamp keeps the sign and the ceiling panel, lights already, from washing
// over the rough walls.
ReflectionProbeSettings vaultReflectionProbe();
} // namespace VaultDemo
