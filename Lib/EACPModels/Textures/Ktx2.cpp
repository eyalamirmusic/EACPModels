#include "Ktx2.h"

#include "BlockCompression.h"

#include <eacp/Core/Utils/Zip.h>

#include <basisu_transcoder.h>
#include <zstd.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace EACPModels
{
namespace
{
constexpr auto identifier = Array<std::uint8_t, 12> {
    0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};

constexpr std::size_t headerEnd = 80;
constexpr std::size_t levelRecordSize = 24;

// The largest side a texture may claim, well past what any device samples.
constexpr std::uint32_t maxExtent = 1u << 16;

enum class Supercompression : std::uint32_t
{
    none = 0,
    basisLz = 1,
    zstandard = 2,
    zlib = 3
};

namespace VkFormat
{
constexpr std::uint32_t undefined = 0;
constexpr std::uint32_t rgba8Unorm = 37;
constexpr std::uint32_t rgba8Srgb = 43;
} // namespace VkFormat

// Read-only little-endian access that refuses to run past the end.
class Reader
{
public:
    explicit Reader(Span<const std::uint8_t> bytesToRead)
        : bytes(bytesToRead)
    {
    }

    std::optional<std::uint32_t> u32(std::size_t offset) const
    {
        return read<std::uint32_t>(offset);
    }

    std::optional<std::uint64_t> u64(std::size_t offset) const
    {
        return read<std::uint64_t>(offset);
    }

    std::optional<Span<const std::uint8_t>> range(std::uint64_t offset,
                                                  std::uint64_t length) const
    {
        if (offset > bytes.getSize() || length > bytes.getSize() - offset)
            return std::nullopt;

        return Span<const std::uint8_t> {bytes.data() + offset,
                                         static_cast<std::size_t>(length)};
    }

private:
    template <typename T>
    std::optional<T> read(std::size_t offset) const
    {
        if (offset > bytes.getSize() || sizeof(T) > bytes.getSize() - offset)
            return std::nullopt;

        auto value = T {};
        for (std::size_t i = 0; i < sizeof(T); ++i)
            value |= static_cast<T>(bytes[offset + i]) << (8 * i);

        return value;
    }

    Span<const std::uint8_t> bytes;
};

struct Header
{
    std::uint32_t vkFormat = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t depth = 0;
    std::uint32_t layers = 0;
    std::uint32_t faces = 0;
    std::uint32_t levels = 0;
    std::uint32_t supercompression = 0;
};

struct Level
{
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
    std::uint64_t uncompressedLength = 0;
};

std::optional<Header> readHeader(const Reader& reader)
{
    auto fields = Array<std::uint32_t, 9> {};

    for (int i = 0; i < 9; ++i)
    {
        auto field = reader.u32(identifier.size() + static_cast<std::size_t>(i) * 4);
        if (!field)
            return std::nullopt;
        fields[i] = *field;
    }

    auto header = Header {};
    header.vkFormat = fields[0];
    header.width = fields[2];
    header.height = fields[3];
    header.depth = fields[4];
    header.layers = fields[5];
    header.faces = fields[6];
    header.levels = std::max(fields[7], 1u);
    header.supercompression = fields[8];
    return header;
}

bool isPlain2D(const Header& header)
{
    auto extentFits = [](std::uint32_t extent)
    { return extent > 0 && extent <= maxExtent; };

    return extentFits(header.width) && extentFits(header.height) && header.depth == 0
           && header.layers <= 1 && header.faces == 1 && header.levels <= 32;
}

std::optional<Vector<Level>> readLevels(const Reader& reader, const Header& header)
{
    auto levels = Vector<Level> {};

    for (std::uint32_t i = 0; i < header.levels; ++i)
    {
        auto at = headerEnd + i * levelRecordSize;
        auto offset = reader.u64(at);
        auto length = reader.u64(at + 8);
        auto uncompressed = reader.u64(at + 16);
        if (!offset || !length || !uncompressed)
            return std::nullopt;

        levels.add(Level {*offset, *length, *uncompressed});
    }

    return levels;
}

std::optional<BlockFormat> blockFormatOf(std::uint32_t vkFormat)
{
    switch (vkFormat)
    {
        case 131:
        case 132:
        case 133:
        case 134:
            return BlockFormat::BC1;
        case 135:
        case 136:
            return BlockFormat::BC2;
        case 137:
        case 138:
            return BlockFormat::BC3;
        case 139:
            return BlockFormat::BC4;
        case 140:
            return BlockFormat::BC4Signed;
        case 141:
            return BlockFormat::BC5;
        case 142:
            return BlockFormat::BC5Signed;
        case 143:
            return BlockFormat::BC6H;
        case 145:
        case 146:
            return BlockFormat::BC7;
        default:
            return std::nullopt;
    }
}

Vector<std::uint8_t> copyOf(Span<const std::uint8_t> bytes)
{
    auto copy = Vector<std::uint8_t> {};
    copy.assign(bytes.begin(), bytes.end());
    return copy;
}

std::optional<Vector<std::uint8_t>>
    zstandardDecompress(Span<const std::uint8_t> data, std::uint64_t expected)
{
    auto output = Vector<std::uint8_t> {};
    output.resize(static_cast<std::size_t>(expected));
    auto written = ZSTD_decompress(
        output.data(), output.getSize(), data.data(), data.getSize());

    if (ZSTD_isError(written) || written != expected)
        return std::nullopt;

    return output;
}

std::optional<Vector<std::uint8_t>> zlibDecompress(Span<const std::uint8_t> data,
                                                   std::uint64_t expected)
{
    auto output = eacp::Zip::decompress(data);
    if (!output || output->getSize() != expected)
        return std::nullopt;

    return output;
}

std::optional<Vector<std::uint8_t>>
    levelBytes(const Reader& reader, const Header& header, const Level& level)
{
    auto stored = reader.range(level.offset, level.length);
    if (!stored)
        return std::nullopt;

    // A level larger than any texture eacp can hold is a broken file.
    if (level.uncompressedLength > std::numeric_limits<std::int32_t>::max())
        return std::nullopt;

    switch (static_cast<Supercompression>(header.supercompression))
    {
        case Supercompression::none:
            return copyOf(*stored);
        case Supercompression::zstandard:
            return zstandardDecompress(*stored, level.uncompressedLength);
        case Supercompression::zlib:
            return zlibDecompress(*stored, level.uncompressedLength);
        case Supercompression::basisLz:
            break;
    }

    return std::nullopt;
}

std::optional<ImageData>
    readBlocks(const Reader& reader, const Header& header, BlockFormat format)
{
    auto levels = readLevels(reader, header);
    if (!levels)
        return std::nullopt;

    auto width = static_cast<int>(header.width);
    auto height = static_cast<int>(header.height);
    auto image = CompressedImage {};
    image.format = format;
    image.levelCount = levels->size();

    for (int i = 0; i < levels->size(); ++i)
    {
        auto bytes = levelBytes(reader, header, (*levels)[i]);
        auto expected =
            levelByteCount(format, levelExtent(width, i), levelExtent(height, i));
        if (!bytes || static_cast<std::int64_t>(bytes->size()) != expected)
            return std::nullopt;

        auto& blocks = image.blocks.getVector();
        blocks.insert(blocks.end(), bytes->begin(), bytes->end());
    }

    auto result = ImageData {};
    result.width = width;
    result.height = height;
    result.compressed = std::move(image);
    return result;
}

std::optional<ImageData> readRgba8(const Reader& reader, const Header& header)
{
    auto levels = readLevels(reader, header);
    if (!levels || levels->empty())
        return std::nullopt;

    auto bytes = levelBytes(reader, header, levels->front());
    auto expected = static_cast<std::int64_t>(header.width) * header.height * 4;
    if (!bytes || static_cast<std::int64_t>(bytes->size()) != expected)
        return std::nullopt;

    auto result = ImageData {};
    result.width = static_cast<int>(header.width);
    result.height = static_cast<int>(header.height);
    result.rgba = std::move(*bytes);
    return result;
}

void initialiseBasisTranscoder()
{
    static const auto initialised = []
    {
        basist::basisu_transcoder_init();
        return true;
    }();
    (void) initialised;
}

struct BasisTarget
{
    BlockFormat format = BlockFormat::BC7;
    basist::transcoder_texture_format transcoded =
        basist::transcoder_texture_format::cTFBC7_RGBA;
};

bool isUastcChannelLayout(const basist::ktx2_transcoder& transcoder,
                          basist::ktx2_df_channel_id layout)
{
    return transcoder.is_uastc() && transcoder.get_dfd_channel_id0() == layout;
}

BasisTarget basisTargetFor(const basist::ktx2_transcoder& transcoder)
{
    using Transcoded = basist::transcoder_texture_format;

    if (transcoder.is_hdr())
        return {BlockFormat::BC6H, Transcoded::cTFBC6H};

    if (isUastcChannelLayout(transcoder, basist::KTX2_DF_CHANNEL_UASTC_RRRG))
        return {BlockFormat::BC5, Transcoded::cTFBC5_RG};

    if (isUastcChannelLayout(transcoder, basist::KTX2_DF_CHANNEL_UASTC_RRR))
        return {BlockFormat::BC4, Transcoded::cTFBC4_R};

    return {};
}

std::optional<ImageData> transcodeBasis(Span<const std::uint8_t> bytes)
{
    if (bytes.getSize() > std::numeric_limits<std::uint32_t>::max())
        return std::nullopt;

    initialiseBasisTranscoder();

    auto transcoder = basist::ktx2_transcoder {};
    if (!transcoder.init(bytes.data(), static_cast<std::uint32_t>(bytes.getSize()))
        || !transcoder.start_transcoding())
        return std::nullopt;

    auto [format, target] = basisTargetFor(transcoder);
    auto width = static_cast<int>(transcoder.get_width());
    auto height = static_cast<int>(transcoder.get_height());
    auto levelCount = static_cast<int>(transcoder.get_levels());

    auto image = CompressedImage {};
    image.format = format;
    image.levelCount = levelCount;
    image.blocks.resize(
        static_cast<std::size_t>(chainByteCount(format, width, height, levelCount)));

    for (int level = 0; level < levelCount; ++level)
    {
        auto blockCount = blocksAcross(levelExtent(width, level))
                          * blocksAcross(levelExtent(height, level));
        auto* output =
            image.blocks.data() + levelOffset(format, width, height, level);

        if (!transcoder.transcode_image_level(static_cast<std::uint32_t>(level),
                                              0,
                                              0,
                                              output,
                                              static_cast<std::uint32_t>(blockCount),
                                              target))
            return std::nullopt;
    }

    auto result = ImageData {};
    result.width = width;
    result.height = height;
    result.compressed = std::move(image);
    return result;
}

bool isBasisPayload(const Header& header)
{
    return header.vkFormat == VkFormat::undefined;
}
} // namespace

bool isKtx2(Span<const std::uint8_t> bytes)
{
    return bytes.getSize() >= identifier.size()
           && std::equal(identifier.begin(), identifier.end(), bytes.data());
}

std::optional<ImageData> readKtx2(Span<const std::uint8_t> bytes)
{
    if (!isKtx2(bytes))
        return std::nullopt;

    auto reader = Reader {bytes};
    auto header = readHeader(reader);
    if (!header || !isPlain2D(*header))
        return std::nullopt;

    if (isBasisPayload(*header))
        return transcodeBasis(bytes);

    if (header->vkFormat == VkFormat::rgba8Unorm
        || header->vkFormat == VkFormat::rgba8Srgb)
        return readRgba8(reader, *header);

    if (auto format = blockFormatOf(header->vkFormat))
        return readBlocks(reader, *header, *format);

    return std::nullopt;
}
} // namespace EACPModels
