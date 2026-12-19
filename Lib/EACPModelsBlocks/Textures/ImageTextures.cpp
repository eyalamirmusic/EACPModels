#include "ImageTextures.h"

#include <EACPModels/Textures/BlockCompression.h>
#include <eacp/GPU/Texture/MipChain.h>

namespace EACPModels::Blocks
{
namespace
{
GPU::TextureFormat linearBlockFormat(BlockFormat format)
{
    switch (format)
    {
        case BlockFormat::BC1:
            return GPU::TextureFormat::BC1RGBA;
        case BlockFormat::BC2:
            return GPU::TextureFormat::BC2RGBA;
        case BlockFormat::BC3:
            return GPU::TextureFormat::BC3RGBA;
        case BlockFormat::BC4:
            return GPU::TextureFormat::BC4RUnorm;
        case BlockFormat::BC4Signed:
            return GPU::TextureFormat::BC4RSnorm;
        case BlockFormat::BC5:
            return GPU::TextureFormat::BC5RGUnorm;
        case BlockFormat::BC5Signed:
            return GPU::TextureFormat::BC5RGSnorm;
        case BlockFormat::BC6H:
            return GPU::TextureFormat::BC6HRGBUfloat;
        case BlockFormat::BC7:
            return GPU::TextureFormat::BC7RGBA;
    }

    return GPU::TextureFormat::BC7RGBA;
}

GPU::TextureFormat rgba8Format(bool srgb)
{
    return srgb ? GPU::TextureFormat::RGBA8UnormSrgb
                : GPU::TextureFormat::RGBA8Unorm;
}

GPU::TextureDescriptor
    levelsDescriptor(const ImageData& image, GPU::TextureFormat format, int levels)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = image.width;
    desc.height = image.height;
    desc.format = format;
    desc.mipLevels = levels;
    return desc;
}

PreparedImageTexture prepareBlockTexture(const ImageData& image, bool srgb)
{
    const auto& blocks = *image.compressed;
    auto result = PreparedImageTexture {};
    result.descriptor = levelsDescriptor(
        image, textureFormatFor(blocks.format, srgb), blocks.levelCount);
    result.imageBytes = blocks.blocks.data();
    return result;
}

void appendLevel(Vector<std::uint8_t>& packed, const Vector<std::uint8_t>& level)
{
    auto& bytes = packed.getVector();
    bytes.insert(bytes.end(), level.data(), level.data() + level.size());
}

// Each level decoded, packed level 0 first, as TextureDescriptor::mipLevels
// takes them.
PreparedImageTexture prepareDecodedChainTexture(const ImageData& image, bool srgb)
{
    const auto& blocks = *image.compressed;
    auto result = PreparedImageTexture {};

    for (int level = 0; level < blocks.levelCount; ++level)
    {
        auto decoded = decodeLevel(blocks, image.width, image.height, level);
        if (!decoded)
            return {};

        appendLevel(result.ownedBytes, *decoded);
    }

    result.descriptor =
        levelsDescriptor(image, rgba8Format(srgb), blocks.levelCount);
    return result;
}

// The chain eacp builds for a mipmapped texture, built here so that it can be
// built off the thread that makes the texture.
PreparedImageTexture prepareMipmappedTexture(const ImageData& image, bool srgb)
{
    auto decoded = image.compressed ? rgbaPixels(image) : Vector<std::uint8_t> {};
    const auto* pixels = image.compressed ? decoded.data() : image.rgba.data();
    auto format = rgba8Format(srgb);
    auto result = PreparedImageTexture {};
    auto chain = GPU::MipChain {};

    if (GPU::canBuildMipChain(format))
        chain = GPU::buildMipChain(pixels, image.width, image.height, format);

    if (!chain.isValid())
    {
        result.descriptor.width = image.width;
        result.descriptor.height = image.height;
        result.descriptor.format = format;
        result.descriptor.mipmapped = true;
        result.ownedBytes = rgbaPixels(image);
        return result;
    }

    result.ownedBytes.reserve(
        GPU::mipChainBytes(format, image.width, image.height, chain.levelCount()));

    for (const auto& level: chain.levels)
        appendLevel(result.ownedBytes, level);

    result.descriptor = levelsDescriptor(image, format, chain.levelCount());
    return result;
}
} // namespace

const void* PreparedImageTexture::bytes() const
{
    return ownedBytes.empty() ? imageBytes : ownedBytes.data();
}

GPU::SamplerDescriptor withAnisotropy(GPU::SamplerDescriptor descriptor,
                                      int anisotropy)
{
    if (descriptor.isFullyLinear())
        descriptor.maxAnisotropy = anisotropy;

    return descriptor;
}

GPU::SamplerDescriptor materialSamplerDescriptor()
{
    auto desc = GPU::SamplerDescriptor {};
    desc.addressU = GPU::SamplerAddressMode::Repeat;
    desc.addressV = GPU::SamplerAddressMode::Repeat;
    desc.addressW = GPU::SamplerAddressMode::Repeat;
    desc.minFilter = GPU::SamplerFilter::Linear;
    desc.magFilter = GPU::SamplerFilter::Linear;
    desc.mipFilter = GPU::SamplerMipFilter::Linear;
    return withAnisotropy(desc);
}

GPU::TextureFormat textureFormatFor(BlockFormat format, bool srgb)
{
    auto linear = linearBlockFormat(format);
    return srgb ? GPU::srgbFormatFor(linear) : linear;
}

bool isBlockAligned(int width, int height)
{
    return width > 0 && height > 0 && width % blockSize == 0
           && height % blockSize == 0;
}

bool canSampleBlocks(const GPU::Device& device, const ImageData& image)
{
    return image.compressed && hasPixels(image)
           && isBlockAligned(image.width, image.height)
           && device.supportsBlockCompression();
}

PreparedImageTexture
    prepareImageTexture(const GPU::Device& device, const ImageData& image, bool srgb)
{
    if (!hasPixels(image))
        return {};

    if (canSampleBlocks(device, image))
        return prepareBlockTexture(image, srgb);

    if (image.compressed && image.compressed->levelCount > 1)
        return prepareDecodedChainTexture(image, srgb);

    return prepareMipmappedTexture(image, srgb);
}

GPU::Texture makeImageTexture(GPU::Device& device,
                              const PreparedImageTexture& prepared)
{
    return device.makeTexture(prepared.descriptor, prepared.bytes());
}

GPU::Texture makeImageTexture(GPU::Device& device, const ImageData& image, bool srgb)
{
    return makeImageTexture(device, prepareImageTexture(device, image, srgb));
}
} // namespace EACPModels::Blocks
