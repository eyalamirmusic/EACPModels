#pragma once

#include "../Model/Texture.h"

#include <cstdint>
#include <optional>

namespace EACPModels
{
constexpr int blockSize = 4;

int bytesPerBlock(BlockFormat format);

int blocksAcross(int texels);

// The extent of a level: half the one above, never below 1.
int levelExtent(int extent, int level);

std::int64_t levelByteCount(BlockFormat format, int width, int height);

// Every level from 0 to levelCount - 1, tightly packed.
std::int64_t
    chainByteCount(BlockFormat format, int width, int height, int levelCount);

// Where a level starts in CompressedImage::blocks.
std::int64_t levelOffset(BlockFormat format, int width, int height, int level);

// Whether the blocks cover the chain the image says it has.
bool isComplete(const CompressedImage& image, int width, int height);

// Whether the image holds a picture at all, decoded or compressed.
bool hasPixels(const ImageData& image);

// One level decoded to RGBA8, the CPU's stand-in for a device without block
// compression, with the channels a GPU samples: BC4 as (r, 0, 0, 255) and
// BC5 as (r, g, 0, 255), signed ones remapped from -1..1 to 0..255 (so they
// read back as unsigned, which a shader then has to undo); BC6H is clamped to
// 0..1, losing its range.
std::optional<Vector<std::uint8_t>>
    decodeLevel(const CompressedImage& image, int width, int height, int level);

// The image's level 0 as RGBA8: its own pixels, or its blocks decoded.
Vector<std::uint8_t> rgbaPixels(const ImageData& image);
} // namespace EACPModels
