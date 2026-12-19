#include "BlockCompression.h"

#define BCDEC_BC4BC5_PRECISE
#include <bcdec.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr int texelsPerBlock = blockSize * blockSize;

using BlockTexels = Array<std::uint8_t, texelsPerBlock * 4>;

std::uint8_t unitToByte(float value)
{
    auto clamped = std::clamp(value, 0.f, 1.f);
    return static_cast<std::uint8_t>(std::lround(clamped * 255.f));
}

std::uint8_t signedToByte(float value)
{
    return unitToByte(value * 0.5f + 0.5f);
}

std::uint8_t channelToByte(float value, bool isSigned)
{
    return isSigned ? signedToByte(value) : unitToByte(value);
}

void decodeBc4(const std::uint8_t* block, BlockTexels& texels, bool isSigned)
{
    auto values = Array<float, texelsPerBlock> {};
    bcdec_bc4_float(block, values.data(), blockSize, isSigned ? 1 : 0);

    for (int i = 0; i < texelsPerBlock; ++i)
    {
        texels[i * 4] = channelToByte(values[i], isSigned);
        texels[i * 4 + 1] = 0;
        texels[i * 4 + 2] = 0;
        texels[i * 4 + 3] = 255;
    }
}

void decodeBc5(const std::uint8_t* block, BlockTexels& texels, bool isSigned)
{
    auto values = Array<float, texelsPerBlock * 2> {};
    bcdec_bc5_float(block, values.data(), blockSize * 2, isSigned ? 1 : 0);

    for (int i = 0; i < texelsPerBlock; ++i)
    {
        texels[i * 4] = channelToByte(values[i * 2], isSigned);
        texels[i * 4 + 1] = channelToByte(values[i * 2 + 1], isSigned);
        texels[i * 4 + 2] = 0;
        texels[i * 4 + 3] = 255;
    }
}

void decodeBc6h(const std::uint8_t* block, BlockTexels& texels)
{
    auto values = Array<float, texelsPerBlock * 3> {};
    bcdec_bc6h_float(block, values.data(), blockSize * 3, 0);

    for (int i = 0; i < texelsPerBlock; ++i)
    {
        for (int channel = 0; channel < 3; ++channel)
            texels[i * 4 + channel] = unitToByte(values[i * 3 + channel]);

        texels[i * 4 + 3] = 255;
    }
}

void decodeBlock(BlockFormat format, const std::uint8_t* block, BlockTexels& texels)
{
    constexpr auto pitch = blockSize * 4;

    switch (format)
    {
        case BlockFormat::BC1:
            bcdec_bc1(block, texels.data(), pitch);
            return;
        case BlockFormat::BC2:
            bcdec_bc2(block, texels.data(), pitch);
            return;
        case BlockFormat::BC3:
            bcdec_bc3(block, texels.data(), pitch);
            return;
        case BlockFormat::BC4:
            decodeBc4(block, texels, false);
            return;
        case BlockFormat::BC4Signed:
            decodeBc4(block, texels, true);
            return;
        case BlockFormat::BC5:
            decodeBc5(block, texels, false);
            return;
        case BlockFormat::BC5Signed:
            decodeBc5(block, texels, true);
            return;
        case BlockFormat::BC6H:
            decodeBc6h(block, texels);
            return;
        case BlockFormat::BC7:
            bcdec_bc7(block, texels.data(), pitch);
            return;
    }
}

void copyBlock(const BlockTexels& texels,
               Vector<std::uint8_t>& pixels,
               int width,
               int height,
               int blockX,
               int blockY)
{
    for (int y = 0; y < blockSize; ++y)
    {
        auto row = blockY * blockSize + y;
        if (row >= height)
            return;

        for (int x = 0; x < blockSize; ++x)
        {
            auto column = blockX * blockSize + x;
            if (column >= width)
                break;

            auto source = (y * blockSize + x) * 4;
            auto target = (static_cast<std::size_t>(row) * width + column) * 4;
            std::copy_n(texels.begin() + source, 4, pixels.begin() + target);
        }
    }
}
} // namespace

int bytesPerBlock(BlockFormat format)
{
    switch (format)
    {
        case BlockFormat::BC1:
        case BlockFormat::BC4:
        case BlockFormat::BC4Signed:
            return 8;
        case BlockFormat::BC2:
        case BlockFormat::BC3:
        case BlockFormat::BC5:
        case BlockFormat::BC5Signed:
        case BlockFormat::BC6H:
        case BlockFormat::BC7:
            return 16;
    }

    return 16;
}

int blocksAcross(int texels)
{
    return (std::max(texels, 1) + blockSize - 1) / blockSize;
}

int levelExtent(int extent, int level)
{
    return std::max(extent >> level, 1);
}

std::int64_t levelByteCount(BlockFormat format, int width, int height)
{
    return static_cast<std::int64_t>(blocksAcross(width)) * blocksAcross(height)
           * bytesPerBlock(format);
}

std::int64_t levelOffset(BlockFormat format, int width, int height, int level)
{
    auto offset = std::int64_t {};

    for (int i = 0; i < level; ++i)
        offset +=
            levelByteCount(format, levelExtent(width, i), levelExtent(height, i));

    return offset;
}

std::int64_t
    chainByteCount(BlockFormat format, int width, int height, int levelCount)
{
    return levelOffset(format, width, height, levelCount);
}

bool isComplete(const CompressedImage& image, int width, int height)
{
    return width > 0 && height > 0 && image.levelCount > 0
           && static_cast<std::int64_t>(image.blocks.size())
                  >= chainByteCount(image.format, width, height, image.levelCount);
}

bool hasPixels(const ImageData& image)
{
    if (image.width <= 0 || image.height <= 0)
        return false;

    if (image.compressed)
        return isComplete(*image.compressed, image.width, image.height);

    auto expected = static_cast<std::int64_t>(image.width) * image.height * 4;
    return static_cast<std::int64_t>(image.rgba.size()) >= expected;
}

std::optional<Vector<std::uint8_t>>
    decodeLevel(const CompressedImage& image, int width, int height, int level)
{
    if (!isComplete(image, width, height) || level < 0 || level >= image.levelCount)
        return std::nullopt;

    auto levelWidth = levelExtent(width, level);
    auto levelHeight = levelExtent(height, level);
    auto pixels = Vector<std::uint8_t> {};
    pixels.resize(static_cast<std::size_t>(levelWidth) * levelHeight * 4);

    const auto* block =
        image.blocks.data() + levelOffset(image.format, width, height, level);
    auto stride = bytesPerBlock(image.format);
    auto texels = BlockTexels {};

    for (int blockY = 0; blockY < blocksAcross(levelHeight); ++blockY)
    {
        for (int blockX = 0; blockX < blocksAcross(levelWidth); ++blockX)
        {
            decodeBlock(image.format, block, texels);
            copyBlock(texels, pixels, levelWidth, levelHeight, blockX, blockY);
            block += stride;
        }
    }

    return pixels;
}

Vector<std::uint8_t> rgbaPixels(const ImageData& image)
{
    if (!hasPixels(image))
        return {};

    if (image.compressed)
        return decodeLevel(*image.compressed, image.width, image.height, 0)
            .value_or(Vector<std::uint8_t> {});

    auto byteCount = static_cast<std::size_t>(image.width) * image.height * 4;
    auto pixels = Vector<std::uint8_t> {};
    pixels.assign(image.rgba.begin(), image.rgba.begin() + byteCount);
    return pixels;
}
} // namespace EACPModels
