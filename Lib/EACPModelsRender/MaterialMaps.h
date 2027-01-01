#pragma once

#include <EACPModels/Model/Model.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

// The material extensions' textures. PbrShader has one texture slot left for all
// of them, so each material's are resampled to one size and stacked as the
// layers of a Texture2DArray, each map keeping its own texCoord set,
// KHR_texture_transform and layer. The array samples through one declared
// sampling (linear, repeat, linear mips): the file's wrap and filter modes
// for these maps are not followed.
enum class MaterialMap
{
    specular,
    specularColour,
    clearcoat,
    clearcoatRoughness,
    clearcoatNormal,
    transmission,
    thickness,
    sheenColour,
    sheenRoughness,
    anisotropy,
    iridescence,
    iridescenceThickness,
    diffuseTransmission,
    diffuseTransmissionColour,
    detailNormal,
    height
};

constexpr int materialMapCount = 16;

// PbrShader's materialMapUvs matrices: two maps to a matrix.
constexpr int materialMapUvMatrices = (materialMapCount + 1) / 2;

// The largest layer side: bigger maps are scaled down to it.
constexpr int maxMaterialMapSize = 2048;

constexpr int indexOf(MaterialMap map)
{
    return static_cast<int>(map);
}

// The material's extension texture slots in MaterialMap order, an empty slot
// where the extension or its texture is absent.
Array<TextureSlot, materialMapCount> materialMapSlots(const Material& material);

// Which of the model's textures a material's array stacks, in layer order,
// the layer each map reads (-1 for none) and the layers' common size.
struct MaterialMapLayout
{
    Vector<int> textures;
    Array<int, materialMapCount> layers {};
    int width = 0;
    int height = 0;

    bool empty() const { return textures.empty(); }
};

// Maps whose texture or image is missing or invalid are left out.
MaterialMapLayout materialMapLayout(const Model& model, const Material& material);

// The layers' RGBA8 pixels, each image bilinearly resized to the layout's
// size, one layer after another.
Vector<std::uint8_t> materialMapPixels(const Model& model,
                                       const MaterialMapLayout& layout);

GPU::Texture makeMaterialMapArray(GPU::Device& device,
                                  const Model& model,
                                  const MaterialMapLayout& layout);

// A one-layer white array for materials with no extension textures.
GPU::Texture makeFallbackMaterialMapArray(GPU::Device& device);
} // namespace EACPModels::Render
