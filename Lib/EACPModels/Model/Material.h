#pragma once

#include "Extras.h"
#include "Texture.h"

#include <limits>
#include <optional>

namespace EACPModels
{
enum class AlphaMode
{
    Opaque,
    Mask,
    Blend
};

// KHR_materials_specular: the dielectric reflection's strength (the texture's
// alpha) and tint (the colour texture's sRGB rgb).
struct SpecularLayer
{
    float factor = 1;
    TextureSlot texture;
    Vec3 colourFactor {1, 1, 1};
    TextureSlot colourTexture;
};

// KHR_materials_clearcoat: a smooth dielectric coat over the base, its
// strength from the texture's red, its roughness from its texture's green.
struct ClearcoatLayer
{
    float factor = 0;
    TextureSlot texture;
    float roughnessFactor = 0;
    TextureSlot roughnessTexture;
    TextureSlot normalTexture;
    float normalScale = 1;
};

// KHR_materials_transmission: the share of the diffuse base that light passes
// through instead, from the texture's red.
struct TransmissionLayer
{
    float factor = 0;
    TextureSlot texture;
};

// KHR_materials_volume: the thickness (the texture's green, in the mesh's
// units) and the colour light fades to over attenuationDistance inside it.
struct VolumeLayer
{
    float thicknessFactor = 0;
    TextureSlot thicknessTexture;
    float attenuationDistance = std::numeric_limits<float>::infinity();
    Vec3 attenuationColour {1, 1, 1};
};

// KHR_materials_sheen: a cloth-like retroreflective layer over the base, its
// colour from the texture's sRGB rgb, its roughness from its texture's alpha.
struct SheenLayer
{
    Vec3 colourFactor;
    TextureSlot colourTexture;
    float roughnessFactor = 0;
    TextureSlot roughnessTexture;
};

// KHR_materials_anisotropy: the specular lobe stretched along a direction in
// the tangent plane, rotated from the tangent by `rotation` radians. The
// texture's red and green are a direction in [-1, 1] and its blue scales the
// strength.
struct AnisotropyLayer
{
    float strength = 0;
    float rotation = 0;
    TextureSlot texture;
};

// KHR_materials_iridescence: a thin film over the base whose interference
// tints the reflection. Its thickness, in nanometres, runs from thicknessMin
// to thicknessMax with the thickness texture's green (thicknessMax without
// one); its strength is the factor times the texture's red.
struct IridescenceLayer
{
    float factor = 0;
    TextureSlot texture;
    float ior = 1.3f;
    float thicknessMin = 100;
    float thicknessMax = 400;
    TextureSlot thicknessTexture;
};

// KHR_materials_diffuse_transmission: the share of the diffuse base (the
// texture's alpha) that scatters through to the other side, tinted by the
// colour (the colour texture's sRGB rgb).
struct DiffuseTransmissionLayer
{
    float factor = 0;
    TextureSlot texture;
    Vec3 colourFactor {1, 1, 1};
    TextureSlot colourTexture;
};

// EACP_materials_height: the surface's relief, for parallax. The texture's
// red is the height, white at the surface and black scale metres below it.
// The extension holds heightTexture ({index, texCoord}) and heightScale.
inline constexpr auto heightExtension = "EACP_materials_height";

struct HeightLayer
{
    TextureSlot texture;
    float scale = 0;
};

// Metallic flakes under the clearcoat, as in car paint: no glTF extension
// carries them, so they come from the material's extras (flakeProperties).
// coverage is the share of the surface the flakes cover, colour their
// reflectance, roughness how far each flake's normal tilts from the
// surface's, and density the flakes per texture-coordinate unit.
struct FlakeLayer
{
    float coverage = 0;
    Vec3 colour {1, 1, 1};
    float roughness = 0.3f;
    float density = 400;
};

// The material extras keys a flake layer is read from: flakeCoverage (above
// 0 turns the layer on), flakeColour ([r, g, b], linear), flakeRoughness and
// flakeDensity. Blender writes them from the material's custom properties.
namespace FlakeProperties
{
inline constexpr auto coverage = "flakeCoverage";
inline constexpr auto colour = "flakeColour";
inline constexpr auto roughness = "flakeRoughness";
inline constexpr auto density = "flakeDensity";
} // namespace FlakeProperties

std::optional<FlakeLayer> flakeLayerFrom(const Extras& extras);

// EACP_materials_detail: a finer tangent-space normal map tiled over the
// base one, such as skin pores. The extension holds detailNormalTexture
// ({index, texCoord}), detailTiling and detailStrength. tiling is the map's
// repeats per texture-coordinate unit and strength scales the normal's x and
// y, as normalScale does.
inline constexpr auto detailExtension = "EACP_materials_detail";

struct DetailLayer
{
    TextureSlot normalTexture;
    float tiling = 1;
    float strength = 1;
};

enum class SurfaceModel
{
    Standard,
    Skin,
    Eye,
    Hair
};

// How hair turns its texture's alpha into coverage: as the material's
// alphaMode says, or by a hashed (stochastic) test that needs no sorting.
enum class HairAlpha
{
    FromAlphaMode,
    Hashed
};

// What a surface is made of where the metallic-roughness model falls short.
// No glTF extension carries it, so it comes from the material's extras
// (SurfaceProperties). Each value matters only to the model it is named for.
struct SurfaceSettings
{
    SurfaceModel model = SurfaceModel::Standard;

    // The distance light spreads under the skin, in metres for red, green and
    // blue: by default the diffuse mean free paths measured for human skin.
    Vec3 skinScatterRadius {0.00367f, 0.00137f, 0.00068f};

    // The second, broader highlight's perceptual roughness as a multiple of the
    // material's own, above 0 and at most 4. Blocks::SkinSpecular's
    // broadRoughness: its tight highlight keeps a multiple of its own.
    float skinSecondRoughnessScale = 1.3f;

    // The iris's radius around the centre of the eye's texture, in
    // texture-coordinate units.
    float eyeIrisRadius = 0.15f;

    // How far the cuticle's scales tilt the highlight towards the root, in
    // radians: about 3 degrees.
    float hairShift = 0.05f;

    HairAlpha hairAlpha = HairAlpha::FromAlphaMode;
};

// The material extras keys: surfaceModel ("skin", "eye" or "hair"),
// skinScatterRadius (a number for every channel, or [r, g, b]),
// skinSecondRoughnessScale, eyeIrisRadius, hairShift and hairAlpha
// ("hashed"). A missing or unusable value keeps its default.
namespace SurfaceProperties
{
inline constexpr auto model = "surfaceModel";
inline constexpr auto skinScatterRadius = "skinScatterRadius";
inline constexpr auto skinSecondRoughnessScale = "skinSecondRoughnessScale";
inline constexpr auto eyeIrisRadius = "eyeIrisRadius";
inline constexpr auto hairShift = "hairShift";
inline constexpr auto hairAlpha = "hairAlpha";
} // namespace SurfaceProperties

SurfaceSettings surfaceSettingsFrom(const Extras& extras);

struct Material
{
    std::string name;
    Vec4 baseColourFactor {1, 1, 1, 1};
    TextureSlot baseColourTexture;
    float metallicFactor = 1;
    float roughnessFactor = 1;
    TextureSlot metallicRoughnessTexture;
    TextureSlot normalTexture;
    float normalScale = 1;
    TextureSlot occlusionTexture;
    float occlusionStrength = 1;
    TextureSlot emissiveTexture;
    Vec3 emissiveFactor;
    float emissiveStrength = 1;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool unlit = false;

    // KHR_materials_ior, and the extensions present on the material.
    float ior = 1.5f;
    std::optional<SpecularLayer> specular;
    std::optional<ClearcoatLayer> clearcoat;
    std::optional<TransmissionLayer> transmission;
    std::optional<VolumeLayer> volume;
    std::optional<SheenLayer> sheen;
    std::optional<AnisotropyLayer> anisotropy;
    std::optional<IridescenceLayer> iridescence;
    std::optional<DiffuseTransmissionLayer> diffuseTransmission;
    std::optional<HeightLayer> height;

    // KHR_materials_dispersion: how far the volume's ior spreads over the
    // spectrum, 20 / Abbe number; 0 for none.
    float dispersion = 0;

    std::optional<FlakeLayer> flakes;
    std::optional<DetailLayer> detail;
    SurfaceSettings surface;

    Extras extras;
};

// The map tangents are made for: the normal map, or the detail map of a
// material with no other. Its textureIndex is -1 when there is neither.
const TextureSlot& tangentMapSlot(const Material& material);
} // namespace EACPModels
