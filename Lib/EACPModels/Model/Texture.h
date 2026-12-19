#pragma once

#include "../Common.h"

#include <cstdint>
#include <optional>
#include <string>

namespace EACPModels
{
// The BC formats a KTX2 file can carry, each 4x4 texels to a block. Colour
// space is not part of it: the renderer picks the sRGB twin per use, as it
// does for a PNG.
enum class BlockFormat
{
    BC1,
    BC2,
    BC3,
    BC4,
    BC4Signed,
    BC5,
    BC5Signed,
    BC6H,
    BC7
};

// Blocks as they came off disk: every level of the chain tightly packed,
// level 0 first, each level rounded up to whole blocks.
struct CompressedImage
{
    BlockFormat format = BlockFormat::BC7;
    int levelCount = 1;
    Vector<std::uint8_t> blocks;
};

// A decoded picture holds rgba; a block-compressed one (KTX2) holds
// compressed and leaves rgba empty until something decodes it
// (rgbaPixels in Textures/BlockCompression.h).
struct ImageData
{
    std::string name;
    int width = 0;
    int height = 0;
    Vector<std::uint8_t> rgba;
    std::optional<CompressedImage> compressed;
};

enum class Wrap
{
    Repeat,
    MirroredRepeat,
    ClampToEdge
};

enum class Filter
{
    Nearest,
    Linear
};

enum class MipFilter
{
    Disabled,
    Nearest,
    Linear
};

struct Sampler
{
    Wrap wrapS = Wrap::Repeat;
    Wrap wrapT = Wrap::Repeat;
    Filter minFilter = Filter::Linear;
    Filter magFilter = Filter::Linear;
    MipFilter mipFilter = MipFilter::Linear;
};

struct TextureRef
{
    int imageIndex = -1;
    int samplerIndex = -1;
};

struct TextureTransform
{
    Vec2 offset;
    float rotation = 0;
    Vec2 scale {1, 1};
};

struct TextureSlot
{
    int textureIndex = -1;
    int texCoord = 0;
    TextureTransform transform;
    bool srgb = false;
};
} // namespace EACPModels
