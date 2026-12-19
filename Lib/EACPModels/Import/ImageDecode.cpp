#include "ImageDecode.h"
#include "OwnedResource.h"

#include "../Textures/Ktx2.h"

#include <limits>

// Keep the loader's decoder local to this file. eacp-graphics also defines stbi_*.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_HDR
#include <stb_image.h>

namespace EACPModels
{
std::optional<ImageData> decodeRgba8(Span<const std::uint8_t> encoded)
{
    if (encoded.empty() || encoded.getSize() > std::numeric_limits<int>::max())
        return std::nullopt;

    auto image = ImageData {};
    auto length = static_cast<int>(encoded.getSize());
    auto pixels = makeOwned<Detail::OwnedResource<stbi_uc, stbi_image_free>>();
    pixels->value = stbi_load_from_memory(encoded.data(),
                                          length,
                                          &image.width,
                                          &image.height,
                                          nullptr,
                                          STBI_rgb_alpha);
    if (!pixels->value)
        return std::nullopt;

    auto bytes = static_cast<std::size_t>(image.width) * image.height * 4;
    image.rgba.assign(pixels->value, pixels->value + bytes);
    return image;
}

std::optional<ImageData> decodeImage(Span<const std::uint8_t> encoded)
{
    if (isKtx2(encoded))
        return readKtx2(encoded);

    return decodeRgba8(encoded);
}
} // namespace EACPModels
