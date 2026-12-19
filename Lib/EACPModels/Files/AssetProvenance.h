#pragma once

#include "../Common.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace EACPModels
{
struct Model;

// What blender_export_assets (CMake/BlenderExport.cmake) records in the .glb it
// exports, as asset.extras.eacpProvenance: the source it came from and the
// hashes of everything that went into it, so a stale committed export is
// found without Blender.
struct AssetProvenance
{
    int formatVersion = 0;
    std::string source;
    std::string sourceKind;
    std::string sourceSha256;
    std::string dependenciesSha256;
    std::string exportScriptSha256;
    Vector<std::string> options;

    // The encoders the export ran besides Blender, "<tool> <version>" each
    // (blender_export_assets' ENCODERS), as "basisu 2.50.0".
    Vector<std::string> encoders;
    std::string blenderVersion;
};

inline constexpr std::string_view assetProvenanceKey = "eacpProvenance";

// From a .glb's bytes or a .gltf's JSON text; nullopt when it records none.
std::optional<AssetProvenance> readAssetProvenance(Span<const std::uint8_t> bytes);
std::optional<AssetProvenance> readAssetProvenance(const FilePath& file);

// From an imported model's asset extras.
std::optional<AssetProvenance> readAssetProvenance(const Model& model);

// Text sources (.py, .json, .cpp and the like) hash with CRLF read as LF, so a
// Windows checkout hashes as the commit does; other files hash as their bytes.
bool isAssetSourceHashedAsText(const FilePath& file);

// The SHA-256, in lowercase hex, that the provenance records for a source.
// Empty when the file cannot be read.
std::string computeAssetSourceSha256(const FilePath& file);
} // namespace EACPModels
