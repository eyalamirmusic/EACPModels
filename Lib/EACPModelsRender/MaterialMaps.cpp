#include "MaterialMaps.h"

#include <EACPModels/Textures/BlockCompression.h>
#include <EACPModelsBlocks/Textures/TextureArrays.h>

#include <algorithm>
#include <cstdint>

namespace EACPModels::Render
{
namespace
{
const ImageData* imageOf(const Model& model, int texture)
{
    if (texture < 0 || texture >= model.textures.size())
        return nullptr;

    auto index = model.textures[texture].imageIndex;
    if (index < 0 || index >= model.images.size())
        return nullptr;

    const auto& image = model.images[index];
    return hasPixels(image) ? &image : nullptr;
}

Vector<const ImageData*> layerImages(const Model& model,
                                     const MaterialMapLayout& layout)
{
    auto images = Vector<const ImageData*> {};

    for (auto texture: layout.textures)
        images.add(imageOf(model, texture));

    return images;
}

int layerOf(MaterialMapLayout& layout, int texture)
{
    auto found = std::find(layout.textures.begin(), layout.textures.end(), texture);
    if (found != layout.textures.end())
        return static_cast<int>(found - layout.textures.begin());

    layout.textures.add(texture);
    return layout.textures.size() - 1;
}

} // namespace

Array<TextureSlot, materialMapCount> materialMapSlots(const Material& material)
{
    auto slots = Array<TextureSlot, materialMapCount> {};
    auto place = [&](MaterialMap map, const TextureSlot& slot)
    { slots[indexOf(map)] = slot; };

    if (const auto& specular = material.specular)
    {
        place(MaterialMap::specular, specular->texture);
        place(MaterialMap::specularColour, specular->colourTexture);
    }

    if (const auto& clearcoat = material.clearcoat)
    {
        place(MaterialMap::clearcoat, clearcoat->texture);
        place(MaterialMap::clearcoatRoughness, clearcoat->roughnessTexture);
        place(MaterialMap::clearcoatNormal, clearcoat->normalTexture);
    }

    if (const auto& transmission = material.transmission)
        place(MaterialMap::transmission, transmission->texture);

    if (const auto& volume = material.volume)
        place(MaterialMap::thickness, volume->thicknessTexture);

    if (const auto& sheen = material.sheen)
    {
        place(MaterialMap::sheenColour, sheen->colourTexture);
        place(MaterialMap::sheenRoughness, sheen->roughnessTexture);
    }

    if (const auto& anisotropy = material.anisotropy)
        place(MaterialMap::anisotropy, anisotropy->texture);

    if (const auto& iridescence = material.iridescence)
    {
        place(MaterialMap::iridescence, iridescence->texture);
        place(MaterialMap::iridescenceThickness, iridescence->thicknessTexture);
    }

    if (const auto& diffuse = material.diffuseTransmission)
    {
        place(MaterialMap::diffuseTransmission, diffuse->texture);
        place(MaterialMap::diffuseTransmissionColour, diffuse->colourTexture);
    }

    if (const auto& detail = material.detail)
        place(MaterialMap::detailNormal, detail->normalTexture);

    if (const auto& height = material.height)
        place(MaterialMap::height, height->texture);

    return slots;
}

MaterialMapLayout materialMapLayout(const Model& model, const Material& material)
{
    auto layout = MaterialMapLayout {};
    layout.layers.fill(-1);
    auto slots = materialMapSlots(material);

    for (int map = 0; map < materialMapCount; ++map)
    {
        auto texture = slots[map].textureIndex;
        const auto* image = imageOf(model, texture);
        if (image == nullptr)
            continue;

        layout.layers[map] = layerOf(layout, texture);
        layout.width = std::max(layout.width, image->width);
        layout.height = std::max(layout.height, image->height);
    }

    layout.width = std::min(layout.width, maxMaterialMapSize);
    layout.height = std::min(layout.height, maxMaterialMapSize);
    return layout;
}

Vector<std::uint8_t> materialMapPixels(const Model& model,
                                       const MaterialMapLayout& layout)
{
    auto images = layerImages(model, layout);
    return Blocks::resizedLayers(images, layout.width, layout.height);
}

GPU::Texture makeMaterialMapArray(GPU::Device& device,
                                  const Model& model,
                                  const MaterialMapLayout& layout)
{
    auto images = layerImages(model, layout);
    return Blocks::makeTextureArray(device, images, false, maxMaterialMapSize);
}

GPU::Texture makeFallbackMaterialMapArray(GPU::Device& device)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = 1;
    desc.height = 1;
    desc.format = GPU::TextureFormat::RGBA8Unorm;
    desc.kind = GPU::TextureType::TwoDArray;
    desc.arrayLength = 1;
    const auto pixel = Array<std::uint8_t, 4> {255, 255, 255, 255};
    return device.makeTexture(desc, pixel.data());
}
} // namespace EACPModels::Render
