#include <EACPModels/EACPModels.h>
#include <EACPModels/Import/ImageDecode.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Zip.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
namespace Base64 = eacp::Base64;

namespace TextureTests
{
namespace
{
using Bytes = Vector<std::uint8_t>;

constexpr std::uint32_t vkBc1Rgba = 133;
constexpr std::uint32_t vkBc4 = 139;
constexpr std::uint32_t vkRgba8 = 37;

// basisu 2.50 encoding of an 8x8 picture of (200, 40, 40): ETC1S with
// BasisLZ, and UASTC supercompressed with Zstandard.
constexpr std::string_view etc1sRed =
    "q0tUWCAyMLsNChoKAAAAAAEAAAAIAAAACAAAAAAAAAAAAAAAAQAAAAEAAAABAAAAaAAAACwAAACUAA"
    "AAJAAAALgAAAAAAAAAgQAAAAAAAAA5AQAAAAAAAAEAAAAAAAAAAAAAAAAAAAAsAAAAAAAAAAIAKACj"
    "AQIAAwMAAAgAAAAAAAAAAAA/AAAAAAAAAAAA/////x8AAABLVFh3cml0ZXIAQmFzaXMgVW5pdmVyc2"
    "FsIDIuNTAAAAEAAQApAAAABQAAACsAAAAAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAABwAQAAAAAAACi"
    "ApgSAAAAAABAogMCgAkAAAAAAABEADABAAAAAACAwPz///8HFMBEAAAAAAAAEiEAmAAAAAAAAEAIAR"
    "MBAAAAAABIGwFgAkAAAAAAABEIAAA=";

constexpr std::string_view uastcRed =
    "q0tUWCAyMLsNChoKAAAAAAEAAAAIAAAACAAAAAAAAAAAAAAAAQAAAAEAAAACAAAAaAAAACwAAACUAA"
    "AAJAAAAAAAAAAAAAAAAAAAAAAAAAC4AAAAAAAAABkAAAAAAAAAQAAAAAAAAAAsAAAAAAAAAAIAKACm"
    "AQIAAwMAABAAAAAAAAAAAAB/AAAAAAAAAAAA/////x8AAABLVFh3cml0ZXIAQmFzaXMgVW5pdmVyc2"
    "FsIDIuNTAAACi1L/0gQIUAAEAXGQXlP8jGAAIAzYyAAFw=";

// One BC1 block of solid green as a Zstandard frame.
constexpr std::uint8_t zstandardGreenBlock[] {0x28,
                                              0xb5,
                                              0x2f,
                                              0xfd,
                                              0x20,
                                              0x08,
                                              0x41,
                                              0x00,
                                              0x00,
                                              0xe0,
                                              0x07,
                                              0xe0,
                                              0x07,
                                              0x00,
                                              0x00,
                                              0x00,
                                              0x00};

struct Level
{
    Bytes stored;
    std::uint64_t uncompressedLength = 0;
};

struct Ktx2Layout
{
    std::uint32_t vkFormat = vkBc1Rgba;
    std::uint32_t width = 8;
    std::uint32_t height = 8;
    std::uint32_t layers = 0;
    std::uint32_t faces = 1;
    std::uint32_t supercompression = 0;
};

template <typename T>
void append(Bytes& bytes, T value)
{
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bytes.add(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
}

// A KTX2 file with no data format descriptor and no key/value data: what
// readKtx2 needs, level 0 first in the index and last in the file.
Bytes ktx2File(const Ktx2Layout& layout, const Vector<Level>& levels)
{
    auto bytes = Bytes {
        0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};
    for (auto field: {layout.vkFormat,
                      1u,
                      layout.width,
                      layout.height,
                      0u,
                      layout.layers,
                      layout.faces,
                      static_cast<std::uint32_t>(levels.size()),
                      layout.supercompression})
        append(bytes, field);

    for (int i = 0; i < 4; ++i)
        append(bytes, std::uint32_t {});
    append(bytes, std::uint64_t {});
    append(bytes, std::uint64_t {});

    auto dataStart = bytes.getSize() + levels.getSize() * 24;
    auto offsets = Vector<std::uint64_t> {};
    offsets.resize(levels.size());
    auto offset = static_cast<std::uint64_t>(dataStart);

    for (int i = levels.size() - 1; i >= 0; --i)
    {
        offsets[i] = offset;
        offset += levels[i].stored.getSize();
    }

    for (int i = 0; i < levels.size(); ++i)
    {
        append(bytes, offsets[i]);
        append(bytes, static_cast<std::uint64_t>(levels[i].stored.getSize()));
        append(bytes, levels[i].uncompressedLength);
    }

    for (int i = levels.size() - 1; i >= 0; --i)
        for (auto byte: levels[i].stored)
            bytes.add(byte);

    return bytes;
}

Bytes solidBc1Blocks(std::uint16_t colour, int blockCount)
{
    auto bytes = Bytes {};

    for (int i = 0; i < blockCount; ++i)
    {
        append(bytes, colour);
        append(bytes, colour);
        append(bytes, std::uint32_t {});
    }

    return bytes;
}

Level plainLevel(Bytes stored)
{
    auto length = static_cast<std::uint64_t>(stored.getSize());
    return Level {std::move(stored), length};
}

constexpr std::uint16_t red565 = 0xF800;
constexpr std::uint16_t green565 = 0x07E0;
constexpr std::uint16_t blue565 = 0x001F;

// 8x8, 4x4 and 2x2: red, green, blue.
Vector<Level> threeLevelChain()
{
    return {plainLevel(solidBc1Blocks(red565, 4)),
            plainLevel(solidBc1Blocks(green565, 1)),
            plainLevel(solidBc1Blocks(blue565, 1))};
}

bool allPixels(const Bytes& pixels, Array<std::uint8_t, 4> colour)
{
    if (pixels.empty() || pixels.getSize() % 4 != 0)
        return false;

    for (std::size_t i = 0; i < pixels.getSize(); i += 4)
        for (auto channel = 0; channel < 4; ++channel)
            if (pixels[i + static_cast<std::size_t>(channel)] != colour[channel])
                return false;

    return true;
}

bool near(int value, int expected, int tolerance)
{
    return value >= expected - tolerance && value <= expected + tolerance;
}

Bytes decodedBase64(std::string_view text)
{
    auto decoded = Base64::decode(text).value_or(std::string {});
    auto bytes = Bytes {};
    bytes.assign(decoded.begin(), decoded.end());
    return bytes;
}

std::optional<ImageData> readFile(const Bytes& file)
{
    return readKtx2(file);
}

std::string base64Of(const Bytes& bytes)
{
    auto text = std::string(bytes.begin(), bytes.end());
    return Base64::encode(text);
}
} // namespace

auto tBlockSizes = test("BlockCompression/sizes") = []
{
    check(bytesPerBlock(BlockFormat::BC1) == 8);
    check(bytesPerBlock(BlockFormat::BC4) == 8);
    check(bytesPerBlock(BlockFormat::BC5) == 16);
    check(bytesPerBlock(BlockFormat::BC7) == 16);
    check(levelByteCount(BlockFormat::BC7, 5, 3) == 2 * 1 * 16, "partial blocks");
    check(levelByteCount(BlockFormat::BC1, 1, 1) == 8);
    check(chainByteCount(BlockFormat::BC1, 8, 8, 4) == 32 + 8 + 8 + 8);
    check(levelOffset(BlockFormat::BC1, 8, 8, 2) == 40);
};

auto tReadsChain = test("Ktx2/readsBc1Chain") = []
{
    auto file = ktx2File({}, threeLevelChain());
    check(isKtx2(file));

    auto image = readKtx2(file);
    check(image.has_value());
    if (!image || !image->compressed)
        return;

    check(image->width == 8 && image->height == 8);
    check(image->rgba.empty(), "blocks stay compressed");
    check(hasPixels(*image));
    check(image->compressed->format == BlockFormat::BC1);
    check(image->compressed->levelCount == 3);
    check(image->compressed->blocks.getSize() == 32 + 8 + 8);

    check(allPixels(rgbaPixels(*image), {255, 0, 0, 255}), "level 0 is red");

    auto level1 = decodeLevel(*image->compressed, 8, 8, 1);
    check(level1 && level1->getSize() == 4 * 4 * 4);
    check(level1 && allPixels(*level1, {0, 255, 0, 255}), "level 1 is green");

    auto level2 = decodeLevel(*image->compressed, 8, 8, 2);
    check(level2 && level2->getSize() == 2 * 2 * 4, "clipped to the level");
    check(level2 && allPixels(*level2, {0, 0, 255, 255}), "level 2 is blue");

    check(!decodeLevel(*image->compressed, 8, 8, 3));
};

auto tZlib = test("Ktx2/zlibLevelsAreInflated") = []
{
    auto layout = Ktx2Layout {};
    layout.supercompression = 3;
    auto levels = Vector<Level> {};

    for (const auto& level: threeLevelChain())
        levels.add(
            Level {eacp::Zip::compress(level.stored), level.uncompressedLength});

    auto image = readFile(ktx2File(layout, levels));
    check(image && image->compressed);
    if (image && image->compressed)
        check(image->compressed->blocks.getSize() == 48);
};

auto tZstandard = test("Ktx2/zstandardLevelsAreUnpacked") = []
{
    auto layout = Ktx2Layout {};
    layout.width = 4;
    layout.height = 4;
    layout.supercompression = 2;
    auto stored = Bytes {};
    stored.assign(std::begin(zstandardGreenBlock), std::end(zstandardGreenBlock));

    auto image = readFile(ktx2File(layout, {Level {stored, 8}}));
    check(image.has_value());
    if (image)
        check(allPixels(rgbaPixels(*image), {0, 255, 0, 255}));
};

auto tRgba8 = test("Ktx2/rgba8KeepsLevel0") = []
{
    auto layout = Ktx2Layout {};
    layout.vkFormat = vkRgba8;
    layout.width = 2;
    layout.height = 1;

    auto image = readFile(ktx2File(layout, {plainLevel({1, 2, 3, 4, 5, 6, 7, 8})}));
    check(image.has_value());
    if (!image)
        return;

    check(!image->compressed);
    check(image->rgba == Bytes {1, 2, 3, 4, 5, 6, 7, 8});
};

auto tBc4Channels = test("BlockCompression/bc4SamplesAsRed") = []
{
    auto layout = Ktx2Layout {};
    layout.vkFormat = vkBc4;
    layout.width = 4;
    layout.height = 4;
    auto block = Bytes {200, 200, 0, 0, 0, 0, 0, 0};

    auto image = readFile(ktx2File(layout, {plainLevel(block)}));
    check(image && image->compressed);
    if (image)
        check(allPixels(rgbaPixels(*image), {200, 0, 0, 255}));
};

auto tRejects = test("Ktx2/rejectsBrokenFiles") = []
{
    auto valid = ktx2File({}, threeLevelChain());

    auto badMagic = valid;
    badMagic[1] = 0;
    check(!isKtx2(badMagic));
    check(!readFile(badMagic));

    check(!readKtx2(Span {valid}.first(70)), "truncated header");
    check(!readKtx2(Span {valid}.first(valid.getSize() - 4)), "truncated data");

    auto shortLevel = threeLevelChain();
    shortLevel[0] = plainLevel(solidBc1Blocks(red565, 3));
    check(!readFile(ktx2File({}, shortLevel)), "level smaller than its extent");

    auto layered = Ktx2Layout {};
    layered.layers = 2;
    check(!readFile(ktx2File(layered, threeLevelChain())), "array");

    auto cube = Ktx2Layout {};
    cube.faces = 6;
    check(!readFile(ktx2File(cube, threeLevelChain())), "cube");

    auto unknown = Ktx2Layout {};
    unknown.vkFormat = 23;
    check(!readFile(ktx2File(unknown, threeLevelChain())), "R8G8B8");

    auto empty = Ktx2Layout {};
    empty.width = 0;
    check(!readFile(ktx2File(empty, threeLevelChain())));

    auto basisGarbage = Ktx2Layout {};
    basisGarbage.vkFormat = 0;
    basisGarbage.supercompression = 1;
    check(!readFile(ktx2File(basisGarbage, threeLevelChain())));
};

auto tBasis = test("Ktx2/basisPayloadsTranscodeToBc7") = []
{
    for (auto encoded: {etc1sRed, uastcRed})
    {
        auto image = readFile(decodedBase64(encoded));
        check(image && image->compressed);
        if (!image || !image->compressed)
            continue;

        check(image->width == 8 && image->height == 8);
        check(image->compressed->format == BlockFormat::BC7);
        check(image->compressed->levelCount == 1);

        auto pixels = rgbaPixels(*image);
        check(pixels.getSize() == 8 * 8 * 4);
        if (pixels.getSize() == 8 * 8 * 4)
            check(near(pixels[0], 200, 8) && near(pixels[1], 40, 8)
                      && near(pixels[2], 40, 8) && pixels[3] == 255,
                  "the encoded colour");
    }
};

// The UASTC picture with its data format descriptor naming another channel
// layout (KHR_DF_CHANNEL_UASTC_*), as an encoder does for one- and
// two-channel data.
Bytes uastcRedWithChannels(std::uint8_t channels)
{
    constexpr auto dfdOffsetField = 48;
    constexpr auto firstChannel = 31;

    auto file = decodedBase64(uastcRed);
    auto dfd = static_cast<std::size_t>(file[dfdOffsetField])
               | static_cast<std::size_t>(file[dfdOffsetField + 1]) << 8;
    auto& channel = file[dfd + firstChannel];
    channel = static_cast<std::uint8_t>((channel & 0xF0) | channels);
    return file;
}

auto tUastcRrrg = test("Ktx2/uastcRrrgTranscodesToBc5") = []
{
    constexpr std::uint8_t rrrg = 5;
    auto image = readFile(uastcRedWithChannels(rrrg));
    check(image && image->compressed);
    if (!image || !image->compressed)
        return;

    check(image->compressed->format == BlockFormat::BC5);
    auto pixels = rgbaPixels(*image);
    check(pixels.getSize() == 8 * 8 * 4);
    if (pixels.getSize() == 8 * 8 * 4)
        check(near(pixels[0], 200, 8) && pixels[1] == 255 && pixels[2] == 0,
              "red as x, alpha as y");
};

auto tUastcRrr = test("Ktx2/uastcRrrTranscodesToBc4") = []
{
    constexpr std::uint8_t rrr = 4;
    auto image = readFile(uastcRedWithChannels(rrr));
    check(image && image->compressed);
    if (!image || !image->compressed)
        return;

    check(image->compressed->format == BlockFormat::BC4);
    auto pixels = rgbaPixels(*image);
    check(pixels.getSize() == 8 * 8 * 4);
    if (pixels.getSize() == 8 * 8 * 4)
        check(near(pixels[0], 200, 8) && pixels[1] == 0 && pixels[2] == 0,
              "red alone");
};

auto tDecodeImage = test("ImageDecode/ktx2KeepsBlocks") = []
{
    auto file = ktx2File({}, threeLevelChain());
    auto image = decodeImage(file);
    check(image && image->compressed);
};

auto tIncomplete = test("BlockCompression/incompleteImageHasNoPixels") = []
{
    auto image = ImageData {};
    image.width = 8;
    image.height = 8;
    image.compressed =
        CompressedImage {BlockFormat::BC1, 2, solidBc1Blocks(red565, 4)};
    check(!hasPixels(image), "level 1 missing");
    check(rgbaPixels(image).empty());

    image.compressed->levelCount = 1;
    check(hasPixels(image));
};

namespace
{
std::string basisuDocument(std::string_view basisuUri, bool withFallback)
{
    auto json = std::string(R"({"asset":{"version":"2.0"},)")
                + R"("extensionsUsed":["KHR_texture_basisu"],)";
    if (!withFallback)
        json += R"("extensionsRequired":["KHR_texture_basisu"],)";

    json +=
        R"("materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}],)";
    json += R"("textures":[{)";
    if (withFallback)
        json += R"("source":1,)";
    json += R"("extensions":{"KHR_texture_basisu":{"source":0}}}],)";
    json += R"("images":[{"uri":")" + std::string(basisuUri) + "\"}";
    if (withFallback)
        json +=
            R"(,{"uri":"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII="})";

    return json + "]}";
}

Span<const std::uint8_t> bytesOf(std::string_view text)
{
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

std::string ktx2Uri(const Bytes& file)
{
    return "data:image/ktx2;base64," + base64Of(file);
}
} // namespace

auto tGltfBasisu = test("Ktx2/gltfTextureReadsBasisuImage") = []
{
    auto json = basisuDocument(ktx2Uri(decodedBase64(uastcRed)), false);
    auto result = importGltf(bytesOf(json));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.warnings.empty());
    check(model.textures.size() == 1 && model.textures[0].imageIndex == 0);
    check(model.images.size() == 1 && model.images[0].compressed.has_value());
};

auto tGltfPrefersKtx2 = test("Ktx2/gltfPrefersKtx2OverFallback") = []
{
    auto json = basisuDocument(ktx2Uri(ktx2File({}, threeLevelChain())), true);
    auto result = importGltf(bytesOf(json));
    check(result.model.has_value(), result.error);
    if (result.model)
        check(result.model->textures[0].imageIndex == 0);
};

auto tGltfFallback = test("Ktx2/gltfFallsBackWhereKtx2Fails") = []
{
    auto broken = ktx2File({}, threeLevelChain());
    broken.resize(90);
    auto json = basisuDocument(ktx2Uri(broken), true);
    auto result = importGltf(bytesOf(json));
    check(result.model.has_value(), result.error);
    if (result.model)
        check(result.model->textures[0].imageIndex == 1, "the PNG");

    auto required = importGltf(bytesOf(basisuDocument(ktx2Uri(broken), false)));
    check(!required.model.has_value(), "no fallback to use");
};

auto tAverageColour = test("AverageColour/isTakenInLinearLight") = []
{
    auto image = ImageData {};
    image.width = 2;
    image.height = 1;

    for (auto value: {255, 188, 0, 255, 0, 188, 0, 0})
        image.rgba.add(static_cast<std::uint8_t>(value));

    auto near = [](float a, float b) { return std::abs(a - b) < 5e-3f; };

    auto colour = averageColourOf(image, ColourEncoding::Srgb);
    check(near(colour.all.x, 0.5f) && near(colour.all.y, 0.503f));
    check(near(colour.visible.x, 1.f), "transparent texels do not count");
    check(near(colour.alpha, 0.5f), "half the picture shows");

    auto data = averageColourOf(image, ColourEncoding::Linear);
    check(near(data.all.y, 188.f / 255.f));

    auto empty = averageColourOf(ImageData {}, ColourEncoding::Srgb);
    check(empty.all == Vec3 {1.f, 1.f, 1.f});
};

auto tAverageCompressed = test("AverageColour/readsASmallLevelOfTheChain") = []
{
    auto file = ktx2File({}, threeLevelChain());
    auto image = readKtx2(file);
    check(image && image->compressed.has_value());

    if (!image)
        return;

    auto colour = averageColourOf(*image, ColourEncoding::Srgb);
    check(colour.all.x > 0.9f && colour.all.y < 0.1f, "level 0, already small");
};
} // namespace TextureTests
