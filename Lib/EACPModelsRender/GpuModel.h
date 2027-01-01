#pragma once

#include "MaterialMaps.h"
#include "Tracing/TraceGeometry.h"

#include <EACPModels/LevelOfDetail/MeshSimplification.h>
#include <EACPModels/Maths/UvTransform.h>
#include <EACPModels/Model/Model.h>
#include <EACPModels/Scene/PunctualLights.h>
#include <EACPModelsBlocks/Instances/InstanceLists.h>
#include <eacp/GPU/GPU.h>

#include <cstdint>
#include <optional>

namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

struct GpuVertex
{
    Vec3 position;
    Vec3 normal;
    Vec4 tangent;
    Vec2 uv0;
    Vec2 uv1;
    Vec4 colour {1.f, 1.f, 1.f, 1.f};
    GPU::UInt16x4 joints;
    Vec4 weights;

    // vertexCurvatures' in the rest pose, for skin to wrap light by, or
    // eyeTilts' for an eye to tell which way it looks; 0 on every other
    // material.
    float curvature = 0.f;
};

// One morph target's deltas for one vertex, as PbrShader reads them: record
// (vertex x targetCount + target) x 3 + k of the primitive's delta buffer is
// the position (k = 0), normal (1) and tangent (2) delta in xyz.
struct GpuMorphDelta
{
    Vec4 position;
    Vec4 normal;
    Vec4 tangent;
};

// A coarser way to draw a primitive's vertices (makeCoarserIndices).
struct GpuDetailLevel
{
    GPU::Buffer indexBuffer;
    int indexCount = 0;
    GPU::IndexFormat indexFormat = GPU::IndexFormat::UInt32;

    // The furthest it strays from the finest surface, in the mesh's units.
    float error = 0.f;
};

// A primitive's levels of detail, its finest included.
inline constexpr int mostDetailLevels = 4;

struct GpuPrimitive
{
    std::optional<GPU::Buffer> vertexBuffer;
    std::optional<GPU::Buffer> indexBuffer;
    std::optional<GPU::Buffer> morphDeltaBuffer;
    int vertexCount = 0;
    int indexCount = 0;
    GPU::IndexFormat indexFormat = GPU::IndexFormat::UInt32;
    GPU::PrimitiveTopology topology = GPU::PrimitiveTopology::Triangles;
    int materialIndex = -1;
    Bounds bounds;
    bool skinned = false;
    int jointCount = 0;
    int morphTargetCount = 0;

    // Levels 1 and on, each coarser than the last; level 0 is indexBuffer.
    // Empty unless upload() was asked for them.
    Vector<GpuDetailLevel> coarserLevels;

    bool hasMorphTargets() const;

    // The coarsest level that strays by no more than error, in the mesh's
    // units.
    int levelWithin(float error) const;
};

struct GpuMesh
{
    Vector<GpuPrimitive> primitives;
    Bounds bounds;
    Vector<float> defaultWeights;
};

struct GpuTextureSlot
{
    int texture = -1;
    int sampler = -1;
    int texCoord = 0;
    UvTransform uvTransform;

    // For a MaterialMap: its layer in the material's map array, -1 for none.
    int layer = -1;
};

// The KHR_materials_* parameters as PbrShader reads them. Each extension is
// a shader variant, on only where it changes the result.
struct GpuMaterialExtensions
{
    float ior = 1.5f;

    bool specular = false;
    float specularFactor = 1.f;
    Vec3 specularColourFactor {1.f, 1.f, 1.f};

    float clearcoatFactor = 0.f;
    float clearcoatRoughness = 0.f;
    float clearcoatNormalScale = 1.f;

    float transmissionFactor = 0.f;

    bool volume = false;
    float thicknessFactor = 0.f;

    // 0 when light does not fade inside the volume.
    float attenuationDistance = 0.f;
    Vec3 attenuationColour {1.f, 1.f, 1.f};

    bool sheen = false;
    Vec3 sheenColourFactor;
    float sheenRoughness = 0.f;

    float anisotropyStrength = 0.f;
    float anisotropyRotation = 0.f;

    float iridescenceFactor = 0.f;
    float iridescenceIor = 1.3f;
    float iridescenceThicknessMin = 100.f;
    float iridescenceThicknessMax = 400.f;

    float dispersion = 0.f;

    float diffuseTransmissionFactor = 0.f;
    Vec3 diffuseTransmissionColour {1.f, 1.f, 1.f};

    std::optional<FlakeLayer> flakes;

    // EACP_materials_height: metres from white (the surface) to black.
    float heightScale = 0.f;

    // EACP_materials_detail. Its tiling is in the uvTransform of its map.
    float detailStrength = 0.f;

    SurfaceSettings surface;

    Array<GpuTextureSlot, materialMapCount> maps;

    // The material's array in GpuModel::materialMaps, -1 when it has no maps.
    int mapArray = -1;

    bool hasClearcoat() const { return clearcoatFactor > 0.f; }
    bool hasTransmission() const { return transmissionFactor > 0.f; }
    bool hasVolume() const { return hasTransmission() && volume; }
    bool hasSheen() const { return sheen; }
    bool hasAnisotropy() const { return anisotropyStrength > 0.f; }
    bool hasIridescence() const { return iridescenceFactor > 0.f; }
    bool hasDispersion() const { return hasVolume() && dispersion > 0.f; }
    bool hasDiffuseTransmission() const { return diffuseTransmissionFactor > 0.f; }
    bool hasFlakes() const { return flakes.has_value(); }

    bool hasParallax() const
    {
        return heightScale > 0.f && maps[indexOf(MaterialMap::height)].layer >= 0;
    }
};

struct GpuMaterial
{
    Vec4 baseColourFactor {1.f, 1.f, 1.f, 1.f};
    GpuTextureSlot baseColour;
    GpuTextureSlot metallicRoughness;
    GpuTextureSlot normal;
    GpuTextureSlot occlusion;
    GpuTextureSlot emissive;
    Vec3 emissiveFactor;
    float metallicFactor = 1.f;
    float roughnessFactor = 1.f;
    float normalScale = 1.f;
    float occlusionStrength = 1.f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool unlit = false;

    // Moved by RenderOptions::wind, reading each vertex's sway and phase from
    // uv1 (letSway).
    bool sways = false;

    GpuMaterialExtensions extensions;

    // Casts no shadow, in the maps or traced: blended surfaces, and glass and
    // water, thin or with a volume, that transmit at least half their diffuse
    // light. Shadows are all or nothing, so what transmits less casts a whole
    // one; the tint of what passes, and a transmission texture, are ignored.
    bool letsLightThrough() const
    {
        constexpr auto mostlyTransmissive = 0.5f;
        return alphaMode == AlphaMode::Blend
               || extensions.transmissionFactor >= mostlyTransmissive;
    }
};

// An EXT_mesh_gpu_instancing instance reaches the shaders as the blocks'
// Blocks::InstanceTransform, at Blocks::instanceTransformSlot: its matrix
// relative to the node, and that matrix's normal matrix. The node's own
// matrices stay uniforms, so a node that animates moves its instances without
// touching their buffer.

// Instances of one node that share a handedness, so one instanced draw with
// one front face draws them all.
struct InstanceBatch
{
    // The batch's Blocks::InstanceTransforms: an index into
    // GpuModel::instanceBuffers.
    int transforms = -1;

    // The same transforms on the CPU, as mesh 0's, to cull from.
    Blocks::InstanceLists<> placements {1};
    Vector<Mat4> matrices;
    bool mirrored = false;

    int count() const;
};

struct DrawInstance
{
    int nodeIndex = -1;
    int meshIndex = -1;
    int skinIndex = -1;
    Mat4 worldMatrix;
    Mat4 normalMatrix;
    bool mirrored = false;
    Vector<float> morphWeights;

    // An EXT_mesh_gpu_instancing node's instances relative to it, split into
    // a batch of the instances that keep its handedness and one of those that
    // mirror it; empty for a node drawn once.
    Vector<InstanceBatch> instanceBatches;

    // For a skinned node, the joint palette of the file's rest pose relative
    // to this node (see ModelDeformation::skinPalettes), padded with
    // identities to cover every joint index its primitives use.
    Vector<Mat4> restPalette;

    bool isSkinned() const;
    bool isInstanced() const;
    int instanceCount() const;
};

struct UploadSettings
{
    // Triangle shares (0 to 1, finest first, at most mostDetailLevels - 1) to
    // simplify every rigid primitive to, drawn where the camera or a shadow
    // map cannot tell it from the finest (RenderOptions::detailPixelError,
    // ShadowSettings::detailTexelError). None draws the model as it is.
    Vector<float> coarserDetailShares;
    SimplificationSettings simplification;
};

struct GpuModel
{
    Vector<GpuMesh> meshes;
    Vector<GpuMaterial> materials;
    Vector<GPU::Texture> textures;
    Vector<GPU::Sampler> samplers;
    std::optional<GPU::Texture> fallbackWhiteTexture;
    std::optional<GPU::Texture> fallbackWhiteCube;
    Vector<GPU::Texture> materialMaps;
    std::optional<GPU::Texture> fallbackMaterialMaps;
    GPU::Sampler defaultSampler;
    Vector<DrawInstance> instances;
    Bounds bounds;
    Vector<PunctualLight> lights;
    std::optional<GPU::Buffer> lightBuffer;
    bool usesDefaultLightRig = false;

    // A number of its own for each upload(), so what is kept between frames
    // for one model is never taken for another's at the same address.
    std::uint64_t uploadId = 0;

    // Bound to the joint and morph buffers of draws that read neither.
    std::optional<GPU::Buffer> fallbackStorageBuffer;

    // Every InstanceBatch's transforms, and one identity InstanceTransform
    // bound to the instance slot of draws that are not instanced.
    Vector<GPU::Buffer> instanceBuffers;
    std::optional<GPU::Buffer> identityInstanceBuffer;

    // The LTC and sheen tables (shadingTableRecords) PbrShader reads.
    std::optional<GPU::Buffer> shadingTables;

    // The geometry RenderOptions' ray-traced lighting runs over, kept on the
    // CPU (makeTraceGeometry).
    TraceGeometry traceGeometry;

    static GpuModel upload(const Model& model, const UploadSettings& settings = {});
    bool isValid() const;
};

// Changes a material's emission (its strength included) after upload, in the
// scene and in its ray-traced reflections. Those know a texture by its average,
// which is dim for bright marks on a dark ground: reflectedScale brightens it.
void setEmissiveFactor(GpuModel& model,
                       int materialIndex,
                       const Vec3& factor,
                       float reflectedScale = 1.f);

bool hasTexture(const GpuModel& model, const GpuTextureSlot& slot);

// The slot's sampler, or the model's default where the slot names none.
const GPU::Sampler& samplerFor(const GpuModel& model, const GpuTextureSlot& slot);

// The material's MaterialMap array, or the model's fallback where it has none.
const GPU::Texture& materialMapArrayFor(const GpuModel& model,
                                        const GpuMaterialExtensions& extensions);

// Whether materialMapArrayFor gives the material's own array.
bool hasMaterialMapArray(const GpuModel& model,
                         const GpuMaterialExtensions& extensions);

// Points the program's instance slot at the batch's transforms, or at the
// model's identity transform for a single draw (batch null).
void setInstanceTransforms(GPU::ShaderProgram& program,
                           const GpuModel& model,
                           const InstanceBatch* batch);

// Draws a primitive bound with its program's instances (see
// setInstanceTransforms): instanced for a batch, a plain draw otherwise. level
// is the primitive's level of detail.
void drawPrimitive(GPU::RenderPass& pass,
                   GPU::ShaderProgram& program,
                   const GpuPrimitive& primitive,
                   const InstanceBatch* batch,
                   int level = 0);

// The same with count InstanceTransforms of the caller's in place of a
// batch's, for a program setInstanceTransforms gave that batch.
void drawPrimitive(GPU::RenderPass& pass,
                   GPU::ShaderProgram& program,
                   const GpuPrimitive& primitive,
                   const GPU::BufferRange& transforms,
                   int count,
                   int level = 0);
} // namespace EACPModels::Render
