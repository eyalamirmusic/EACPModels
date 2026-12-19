#pragma once

#include <EACPModels/Model/Texture.h>
#include <eacp/GPU/GPU.h>

#include <optional>

namespace EACPModels::Blocks
{
namespace GPU = eacp::GPU;

// Many material images as the layers of one Texture2DArray, so a program
// reads any number of them through one texture slot and one sampler, picking
// the layer per draw or per instance - the way past the sixteen texture slots
// a stage has. The shader samples it with sample(array, sampler, uv, layer).
//
// The layers share one size and one format, so they keep their blocks only
// when every image is compressed in the same format, size and chain length,
// and the device samples those blocks; otherwise each is decoded and resized
// to RGBA8 at the largest size among them, capped at maxSize, and the chain
// is built from it.
struct TextureArrayPlan
{
    int width = 0;
    int height = 0;
    int layerCount = 0;

    // The format and chain the layers keep, when they stay compressed.
    std::optional<BlockFormat> blocks;
    int levelCount = 1;

    bool empty() const { return layerCount == 0; }
    bool isCompressed() const { return blocks.has_value(); }
};

constexpr int maxTextureArraySize = 2048;

// Images without pixels are refused: the plan is empty if any is missing.
// keepBlocks says whether the device can sample the shared format.
TextureArrayPlan planTextureArray(Span<const ImageData* const> images,
                                  bool keepBlocks,
                                  int maxSize = maxTextureArraySize);

// Each image decoded and bilinearly resized to width x height, RGBA8, one
// layer after another.
Vector<std::uint8_t>
    resizedLayers(Span<const ImageData* const> images, int width, int height);

// The bytes the plan uploads: every layer's chain of blocks, layer by layer,
// or resizedLayers at the plan's size.
Vector<std::uint8_t> textureArrayBytes(Span<const ImageData* const> images,
                                       const TextureArrayPlan& plan);

// An invalid texture when the plan is empty.
GPU::Texture makeTextureArray(GPU::Device& device,
                              Span<const ImageData* const> images,
                              bool srgb,
                              int maxSize = maxTextureArraySize);
} // namespace EACPModels::Blocks
