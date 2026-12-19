#include "AssetProvenance.h"

#include "../Model/Model.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Sha256.h>

#include <Miro/Json.h>
#include <Miro/Reflect.h>

#include <exception>

MIRO_REFLECT_EXTERNAL(EACPModels::AssetProvenance,
                      formatVersion,
                      source,
                      sourceKind,
                      sourceSha256,
                      dependenciesSha256,
                      exportScriptSha256,
                      options,
                      encoders,
                      blenderVersion)

namespace EACPModels
{
namespace Files = eacp::Files;
namespace Json = Miro::Json;

namespace
{
// Must match blender_is_text_asset_source (CMake/BlenderExport/).
constexpr std::string_view textSourceExtensions = "py;txt;json;c;cc;cpp;h;hpp;cmake";

constexpr std::size_t glbHeaderSize = 12;
constexpr std::size_t glbChunkHeaderSize = 8;
constexpr std::uint32_t glbJsonChunkType = 0x4E4F534A;

bool startsWithGlbMagic(Span<const std::uint8_t> bytes)
{
    return bytes.getSize() >= 4 && bytes[0] == 'g' && bytes[1] == 'l'
           && bytes[2] == 'T' && bytes[3] == 'F';
}

std::uint32_t readLittleEndianWord(Span<const std::uint8_t> bytes, std::size_t at)
{
    auto word = std::uint32_t {0};

    for (int i = 3; i >= 0; --i)
    {
        auto index = at + static_cast<std::size_t>(i);
        word = (word << 8) | bytes[index];
    }

    return word;
}

std::optional<std::string_view> glbJsonChunk(Span<const std::uint8_t> bytes)
{
    auto jsonStart = glbHeaderSize + glbChunkHeaderSize;

    if (bytes.getSize() < jsonStart)
        return std::nullopt;

    auto jsonLength = static_cast<std::size_t>(readLittleEndianWord(bytes, 12));

    if (readLittleEndianWord(bytes, 16) != glbJsonChunkType
        || jsonLength > bytes.getSize() - jsonStart)
        return std::nullopt;

    const auto* text = reinterpret_cast<const char*>(bytes.data() + jsonStart);
    return std::string_view {text, jsonLength};
}

std::optional<std::string_view> gltfJsonText(Span<const std::uint8_t> bytes)
{
    if (startsWithGlbMagic(bytes))
        return glbJsonChunk(bytes);

    const auto* text = reinterpret_cast<const char*>(bytes.data());
    return std::string_view {text, bytes.getSize()};
}

const Json::Value* findObjectMember(const Json::Value& value, std::string_view key)
{
    if (!value.isObject())
        return nullptr;

    return Json::find(value.asObject(), key);
}

std::string withLineFeedEndings(const std::string& text)
{
    auto normalised = std::string {};
    normalised.reserve(text.size());

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        auto isCarriageReturnBeforeLineFeed =
            text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n';

        if (!isCarriageReturnBeforeLineFeed)
            normalised.push_back(text[i]);
    }

    return normalised;
}

std::optional<AssetProvenance> provenanceFromRecord(const Json::Value* recorded)
{
    if (recorded == nullptr || !recorded->isObject())
        return std::nullopt;

    return Miro::createFromJSON<AssetProvenance>(*recorded);
}
} // namespace

std::optional<AssetProvenance> readAssetProvenance(Span<const std::uint8_t> bytes)
{
    auto text = gltfJsonText(bytes);

    if (!text)
        return std::nullopt;

    auto document = Json::getParsedValue(*text);
    const auto* asset = findObjectMember(document, "asset");
    const auto* extras = asset ? findObjectMember(*asset, "extras") : nullptr;
    const auto* recorded =
        extras ? findObjectMember(*extras, assetProvenanceKey) : nullptr;

    return provenanceFromRecord(recorded);
}

std::optional<AssetProvenance> readAssetProvenance(const Model& model)
{
    return provenanceFromRecord(model.extras.find(assetProvenanceKey));
}

std::optional<AssetProvenance> readAssetProvenance(const FilePath& file)
{
    if (!Files::isFile(file))
        return std::nullopt;

    try
    {
        auto contents = Files::readFile(file);
        const auto* data = reinterpret_cast<const std::uint8_t*>(contents.data());
        return readAssetProvenance(Span<const std::uint8_t> {data, contents.size()});
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

bool isAssetSourceHashedAsText(const FilePath& file)
{
    return !file.extension().empty() && file.hasExtension(textSourceExtensions);
}

std::string computeAssetSourceSha256(const FilePath& file)
{
    if (!isAssetSourceHashedAsText(file))
        return eacp::computeFileSha256Hex(file);

    if (!Files::isFile(file))
        return {};

    try
    {
        return eacp::computeSha256Hex(withLineFeedEndings(Files::readFile(file)));
    }
    catch (const std::exception&)
    {
        return {};
    }
}
} // namespace EACPModels
