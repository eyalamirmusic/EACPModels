#include "TextureArrays.h"

#include "ImageTextures.h"

#include <EACPModels/Textures/BlockCompression.h>
#include <eacp/Graphics/Image/Image.h>
#include <eacp/Graphics/Image/ImageOps.h>

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
bool sameBlocks(const ImageData& a, const ImageData& b)
{
    return a.width == b.width && a.height == b.height
           && a.compressed->format == b.compressed->format
           && a.compressed->levelCount == b.compressed->levelCount;
}

bool canKeepBlocks(Span<const ImageData* const> images)
{
    const auto& first = *images[0];
    if (!first.compressed || !isBlockAligned(first.width, first.height))
        return false;

    return std::all_of(images.begin(),
                       images.end(),
                       [&](const ImageData* image)
                       { return image->compressed && sameBlocks(*image, first); });
}

Vector<std::uint8_t> resized(const ImageData& image, int width, int height)
{
    auto pixels = rgbaPixels(image);
    if (image.width == width && image.height == height)
        return pixels;

    auto source =
        eacp::Graphics::Image {image.width, image.height, std::move(pixels)};
    return eacp::Graphics::resizeBilinear(source, width, height).pixels();
}
} // namespace

TextureArrayPlan planTextureArray(Span<const ImageData* const> images,
                                  bool keepBlocks,
                                  int maxSize)
{
    auto plan = TextureArrayPlan {};
    auto usable = !images.empty()
                  && std::all_of(images.begin(),
                                 images.end(),
                                 [](const ImageData* image)
                                 { return image != nullptr && hasPixels(*image); });
    if (!usable)
        return plan;

    plan.layerCount = images.size();

    if (keepBlocks && canKeepBlocks(images))
    {
        const auto& first = *images[0];
        plan.width = first.width;
        plan.height = first.height;
        plan.blocks = first.compressed->format;
        plan.levelCount = first.compressed->levelCount;
        return plan;
    }

    for (const auto* image: images)
    {
        plan.width = std::max(plan.width, image->width);
        plan.height = std::max(plan.height, image->height);
    }

    plan.width = std::min(plan.width, maxSize);
    plan.height = std::min(plan.height, maxSize);
    return plan;
}

Vector<std::uint8_t>
    resizedLayers(Span<const ImageData* const> images, int width, int height)
{
    auto layerBytes = static_cast<std::size_t>(width) * height * 4;
    auto pixels = Vector<std::uint8_t> {};
    pixels.resize(layerBytes * images.getSize());

    for (int layer = 0; layer < images.size(); ++layer)
    {
        auto layerPixels = resized(*images[layer], width, height);
        if (layerPixels.getSize() < layerBytes)
            continue;

        std::copy(layerPixels.begin(),
                  layerPixels.begin() + static_cast<std::ptrdiff_t>(layerBytes),
                  pixels.begin() + static_cast<std::ptrdiff_t>(layerBytes * layer));
    }

    return pixels;
}

Vector<std::uint8_t> textureArrayBytes(Span<const ImageData* const> images,
                                       const TextureArrayPlan& plan)
{
    if (plan.empty())
        return {};

    if (!plan.isCompressed())
        return resizedLayers(images, plan.width, plan.height);

    auto bytes = Vector<std::uint8_t> {};
    auto chainBytes = static_cast<std::size_t>(
        chainByteCount(*plan.blocks, plan.width, plan.height, plan.levelCount));

    for (const auto* image: images)
    {
        const auto& blocks = image->compressed->blocks;
        auto& packed = bytes.getVector();
        packed.insert(packed.end(),
                      blocks.begin(),
                      blocks.begin() + static_cast<std::ptrdiff_t>(chainBytes));
    }

    return bytes;
}

GPU::Texture makeTextureArray(GPU::Device& device,
                              Span<const ImageData* const> images,
                              bool srgb,
                              int maxSize)
{
    auto plan = planTextureArray(images, device.supportsBlockCompression(), maxSize);
    if (plan.empty() || plan.layerCount > device.maxTextureLayers())
        return device.makeTexture(GPU::TextureDescriptor {}, nullptr);

    auto desc = GPU::TextureDescriptor {};
    desc.width = plan.width;
    desc.height = plan.height;
    desc.kind = GPU::TextureType::TwoDArray;
    desc.arrayLength = plan.layerCount;

    if (plan.isCompressed())
    {
        desc.format = textureFormatFor(*plan.blocks, srgb);
        desc.mipLevels = plan.levelCount;
    }
    else
    {
        desc.format = srgb ? GPU::TextureFormat::RGBA8UnormSrgb
                           : GPU::TextureFormat::RGBA8Unorm;
        desc.mipmapped = true;
    }

    auto bytes = textureArrayBytes(images, plan);
    return device.makeTexture(desc, bytes.data());
}
} // namespace EACPModels::Blocks
