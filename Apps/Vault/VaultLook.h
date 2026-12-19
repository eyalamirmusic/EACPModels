#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <eacp/GPU/GPU.h>

#include <string_view>

namespace VaultDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// How much the vault asks of the device. Full is the desktop's; Reduced is
// the web's, a phone's and a software rasterizer's: the same scene, lights
// and materials, with smaller shadow maps, a shorter bloom chain and no
// per-sample shading.
enum class VaultQuality
{
    Full,
    Reduced
};

std::string_view qualityName(VaultQuality quality);

// The tier for this platform and GPU::Device::shared().
VaultQuality qualityForThisDevice();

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
// sky that only metal and glass reflect, the vault's own lights carrying
// the picture.
EnvironmentLighting makeVaultEnvironment(const EnvironmentSettings& settings = {});
} // namespace VaultDemo
