#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <cstdint>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using eacp::TemporaryFile;
namespace Files = eacp::Files;

namespace
{
constexpr std::string_view lineFeedTextSha256 =
    "911169ddaaf146aff539f58c26c489af3b892dff0fe283c1c264c65ae5aa59a2";
constexpr std::string_view carriageReturnTextSha256 =
    "58055bdcc73787eb88c78d36f0b4939e9c5dc1c3ad17e25cc85a6833cf1a0cab";

constexpr std::string_view documentWithProvenance =
    R"({"asset":{"version":"2.0","extras":{"blenderVersion":"5.3.1",)"
    R"("eacpProvenance":{"formatVersion":1,"source":"Barn.py",)"
    R"("sourceKind":"generator","sourceSha256":"abc","dependenciesSha256":"def",)"
    R"("exportScriptSha256":"123","options":["--selected-only"],)"
    R"("blenderVersion":"5.3.1"}}}})";

void appendWord(Vector<std::uint8_t>& bytes, std::uint32_t word)
{
    for (int shift = 0; shift < 32; shift += 8)
        bytes.add(static_cast<std::uint8_t>((word >> shift) & 0xFF));
}

void appendText(Vector<std::uint8_t>& bytes, std::string_view text)
{
    for (auto c: text)
        bytes.add(static_cast<std::uint8_t>(c));
}

Vector<std::uint8_t> makeGlbHoldingJson(std::string json)
{
    while (json.size() % 4 != 0)
        json.push_back(' ');

    auto jsonLength = static_cast<std::uint32_t>(json.size());
    auto bytes = Vector<std::uint8_t> {};
    appendText(bytes, "glTF");
    appendWord(bytes, 2);
    appendWord(bytes, 20 + jsonLength);
    appendWord(bytes, jsonLength);
    appendText(bytes, "JSON");
    appendText(bytes, json);
    return bytes;
}

Vector<std::uint8_t> bytesOf(std::string_view text)
{
    auto bytes = Vector<std::uint8_t> {};
    appendText(bytes, text);
    return bytes;
}
} // namespace

auto tProvenanceFromGlb = test("AssetProvenance/readsWhatAGlbRecords") = []
{
    auto glb = makeGlbHoldingJson(std::string {documentWithProvenance});
    auto provenance = readAssetProvenance(glb);

    check(provenance.has_value());
    check(provenance->formatVersion == 1);
    check(provenance->source == "Barn.py");
    check(provenance->sourceKind == "generator");
    check(provenance->sourceSha256 == "abc");
    check(provenance->dependenciesSha256 == "def");
    check(provenance->exportScriptSha256 == "123");
    check(provenance->options.size() == 1);
    check(provenance->options[0] == "--selected-only");
    check(provenance->blenderVersion == "5.3.1");
};

auto tProvenanceEncoders = test("AssetProvenance/readsTheEncoders") = []
{
    auto glb = makeGlbHoldingJson(
        R"({"asset":{"version":"2.0","extras":{"eacpProvenance":{)"
        R"("formatVersion":1,"source":"Vault.py","options":[],)"
        R"("encoders":["basisu 2.50.0"]}}}})");
    auto provenance = readAssetProvenance(glb);

    check(provenance.has_value());
    if (provenance)
        check(provenance->encoders.size() == 1
              && provenance->encoders[0] == "basisu 2.50.0");
};

auto tProvenanceFromGltf = test("AssetProvenance/readsWhatAGltfRecords") = []
{
    auto gltf = bytesOf(documentWithProvenance);
    auto provenance = readAssetProvenance(gltf);

    check(provenance.has_value());
    check(provenance->source == "Barn.py");
};

auto tProvenanceMissing = test("AssetProvenance/noneWhereNothingIsRecorded") = []
{
    auto plain = makeGlbHoldingJson(R"({"asset":{"version":"2.0"}})");
    auto otherExtras = makeGlbHoldingJson(
        R"({"asset":{"version":"2.0","extras":{"blenderVersion":"5.3.1"}}})");
    auto truncated = makeGlbHoldingJson(std::string {documentWithProvenance});
    truncated.resize(30);
    auto notJson = bytesOf("not json");

    check(!readAssetProvenance(plain).has_value());
    check(!readAssetProvenance(otherExtras).has_value());
    check(!readAssetProvenance(truncated).has_value());
    check(!readAssetProvenance(notJson).has_value());
    check(
        !readAssetProvenance(FilePath::tempDirectory() / "no-such.glb").has_value());
};

auto tSourceHashText = test("AssetProvenance/textSourcesHashWithLineFeeds") = []
{
    auto folder = TemporaryFile {};
    Files::createDirectories(folder.path());
    auto lineFeeds = folder.path() / "LineFeeds.py";
    auto carriageReturns = folder.path() / "CarriageReturns.py";
    auto binary = folder.path() / "CarriageReturns.blend";
    Files::writeFile(lineFeeds, "a\nb\n");
    Files::writeFile(carriageReturns, "a\r\nb\r\n");
    Files::writeFile(binary, "a\r\nb\r\n");

    check(isAssetSourceHashedAsText(lineFeeds));
    check(!isAssetSourceHashedAsText(binary));
    check(computeAssetSourceSha256(lineFeeds) == lineFeedTextSha256);
    check(computeAssetSourceSha256(carriageReturns) == lineFeedTextSha256);
    check(computeAssetSourceSha256(binary) == carriageReturnTextSha256);
    check(computeAssetSourceSha256(folder.path() / "Missing.py").empty());
};

// Tests/CMakeLists.txt exports Tests/BuildExport/Box.py through
// blender_export_assets and embeds the Box.glb the build uses.
auto tExportedBoxRecordsSource =
    test("AssetProvenance/exportedBoxRecordsItsSource") = []
{
    auto folder = TemporaryFile {};
    auto box = bundledAssetFile("Box.glb", folder.path());
    check(box.has_value());

    auto provenance = readAssetProvenance(*box);
    check(provenance.has_value());
    check(provenance->formatVersion == 1);
    check(provenance->source == "Box.py");
    check(provenance->sourceKind == "generator");
    check(provenance->sourceSha256 == BLENDER_BOX_SOURCE_SHA256,
          "Box.glb is stale: build where Blender is found and commit it");
    check(provenance->options.empty());
    check(provenance->encoders.empty(), "Box.py runs no encoder");
    check(!provenance->blenderVersion.empty());

    auto imported = importModel(*box);
    check(imported.model.has_value(), imported.error);
};

auto tProvenanceFromModel =
    test("AssetProvenance/readsWhatAnImportedModelRecords") = []
{
    auto folder = TemporaryFile {};
    auto box = bundledAssetFile("Box.glb", folder.path());
    check(box.has_value());

    auto imported = importModel(*box);
    check(imported.model.has_value(), imported.error);

    auto fromModel = readAssetProvenance(*imported.model);
    auto fromFile = readAssetProvenance(*box);
    auto boxBytes = bundledAssetBytes("Box.glb");
    check(boxBytes.has_value());
    auto fromBytes = boxBytes ? readAssetProvenance(*boxBytes) : std::nullopt;
    check(fromBytes.has_value());
    check(fromBytes && fromFile
          && fromBytes->sourceSha256 == fromFile->sourceSha256);
    check(fromModel.has_value());
    check(fromModel->source == "Box.py");
    check(fromModel->sourceSha256 == fromFile->sourceSha256);
    check(fromModel->exportScriptSha256 == fromFile->exportScriptSha256);

    check(!readAssetProvenance(Model {}).has_value());
};

#if defined(BLENDER_BOX_SOURCE)
auto tSourceHashMatchesCMake =
    test("AssetProvenance/sourceHashMatchesTheBuildsHash") = []
{
    check(computeAssetSourceSha256(FilePath {BLENDER_BOX_SOURCE})
          == BLENDER_BOX_SOURCE_SHA256);
};
#endif
