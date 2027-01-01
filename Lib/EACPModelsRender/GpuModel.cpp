#include "GpuModel.h"

#include "EyeTilt.h"
#include "PbrBinding.h"
#include "Tracing/TracedScene.h"

#include <EACPModels/Animation/Hierarchy.h>
#include <EACPModels/Animation/SkinPalette.h>
#include <EACPModels/Geometry/VertexCurvature.h>
#include <EACPModels/Lighting/ShadingTables.h>
#include <EACPModels/Maths/NormalMatrix.h>
#include <EACPModels/Scene/SceneTraversal.h>
#include <EACPModels/Threads/Concurrently.h>
#include <EACPModelsBlocks/Textures/ImageTextures.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>

namespace EACPModels::Render
{
namespace
{
GPU::SamplerAddressMode toAddressMode(Wrap wrap)
{
    switch (wrap)
    {
        case Wrap::Repeat:
            return GPU::SamplerAddressMode::Repeat;
        case Wrap::MirroredRepeat:
            return GPU::SamplerAddressMode::MirrorRepeat;
        case Wrap::ClampToEdge:
            return GPU::SamplerAddressMode::ClampToEdge;
    }

    return GPU::SamplerAddressMode::Repeat;
}

GPU::SamplerFilter toFilter(Filter filter)
{
    switch (filter)
    {
        case Filter::Nearest:
            return GPU::SamplerFilter::Nearest;
        case Filter::Linear:
            return GPU::SamplerFilter::Linear;
    }

    return GPU::SamplerFilter::Linear;
}

GPU::SamplerMipFilter toMipFilter(MipFilter filter)
{
    switch (filter)
    {
        case MipFilter::Disabled:
            return GPU::SamplerMipFilter::None;
        case MipFilter::Nearest:
            return GPU::SamplerMipFilter::Nearest;
        case MipFilter::Linear:
            return GPU::SamplerMipFilter::Linear;
    }

    return GPU::SamplerMipFilter::Linear;
}

GPU::PrimitiveTopology toTopology(Topology topology)
{
    switch (topology)
    {
        case Topology::Points:
            return GPU::PrimitiveTopology::Points;
        case Topology::Lines:
            return GPU::PrimitiveTopology::Lines;
        case Topology::Triangles:
            return GPU::PrimitiveTopology::Triangles;
    }

    return GPU::PrimitiveTopology::Triangles;
}

void markSrgbSlot(Vector<std::uint8_t>& srgbFlags, const TextureSlot& slot)
{
    if (slot.srgb && slot.textureIndex >= 0 && slot.textureIndex < srgbFlags.size())
    {
        srgbFlags[slot.textureIndex] = 1;
    }
}

Vector<std::uint8_t> collectSrgbTextures(const Model& model)
{
    auto flags = Vector<std::uint8_t> {};
    flags.resize(model.textures.size(), 0);

    for (const auto& material: model.materials)
    {
        markSrgbSlot(flags, material.baseColourTexture);
        markSrgbSlot(flags, material.metallicRoughnessTexture);
        markSrgbSlot(flags, material.normalTexture);
        markSrgbSlot(flags, material.occlusionTexture);
        markSrgbSlot(flags, material.emissiveTexture);
    }

    return flags;
}

GPU::Texture makeFallbackWhiteTexture(GPU::Device& device)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = 1;
    desc.height = 1;
    desc.format = GPU::TextureFormat::RGBA8Unorm;
    const auto pixel = Array<std::uint8_t, 4> {255, 255, 255, 255};
    return device.makeTexture(desc, pixel.data());
}

GPU::Texture makeFallbackWhiteCube(GPU::Device& device)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = 1;
    desc.height = 1;
    desc.format = GPU::TextureFormat::RGBA8Unorm;
    desc.cube = true;
    auto pixels = Array<std::uint8_t, 24> {};
    pixels.fill(255);
    return device.makeTexture(desc, pixels.data());
}

GPU::Buffer makeFallbackStorageBuffer(GPU::Device& device)
{
    const auto identity = Mat4 {};
    return device.makeBuffer(
        identity.data(), sizeof(float) * 16, GPU::BufferUsage::Storage);
}

GPU::Buffer makeShadingTableBuffer(GPU::Device& device)
{
    const auto& records = shadingTableRecords();
    return device.makeBuffer(records.data(),
                             static_cast<std::int64_t>(records.size())
                                 * sizeof(float),
                             GPU::BufferUsage::Storage);
}

GPU::Buffer makeIdentityInstanceBuffer(GPU::Device& device)
{
    const auto identity = Blocks::InstanceTransform::from(Mat4 {});
    return device.makeBuffer(
        &identity, sizeof(Blocks::InstanceTransform), GPU::BufferUsage::Vertex);
}

void uploadLights(GPU::Device& device, const Model& model, GpuModel& result)
{
    result.lights = gatherSceneLights(model);
    result.usesDefaultLightRig = result.lights.empty();

    if (result.usesDefaultLightRig)
        result.lights = defaultLightRig();

    result.lightBuffer.emplace(makeLightBuffer(device, result.lights));
}

GPU::Sampler makeDefaultSampler(GPU::Device& device)
{
    return device.makeSampler(Blocks::materialSamplerDescriptor());
}

void uploadSamplers(GPU::Device& device, const Model& model, GpuModel& result)
{
    result.samplers.reserve(model.samplers.size());

    for (const auto& sampler: model.samplers)
    {
        auto desc = GPU::SamplerDescriptor {};
        desc.addressU = toAddressMode(sampler.wrapS);
        desc.addressV = toAddressMode(sampler.wrapT);
        desc.addressW = GPU::SamplerAddressMode::Repeat;
        desc.minFilter = toFilter(sampler.minFilter);
        desc.magFilter = toFilter(sampler.magFilter);
        desc.mipFilter = toMipFilter(sampler.mipFilter);
        result.samplers.add(device.makeSampler(Blocks::withAnisotropy(desc)));
    }
}

void uploadTextures(GPU::Device& device, const Model& model, GpuModel& result)
{
    auto srgbFlags = collectSrgbTextures(model);
    auto prepared = Vector<Blocks::PreparedImageTexture> {};
    prepared.resize(model.textures.size());

    forEachConcurrently(
        model.textures.size(),
        [&](int i)
        {
            auto imageIndex = model.textures[i].imageIndex;
            if (imageIndex >= 0 && imageIndex < model.images.size())
                prepared[i] = Blocks::prepareImageTexture(
                    device, model.images[imageIndex], srgbFlags[i] != 0);
        });

    result.textures.reserve(model.textures.size());

    for (const auto& texture: prepared)
        result.textures.add(Blocks::makeImageTexture(device, texture));
}

GpuTextureSlot convertSlot(const Model& model, const TextureSlot& slot)
{
    auto result = GpuTextureSlot {};
    result.texCoord = slot.texCoord;
    result.uvTransform = uvTransformOf(slot.transform);

    if (slot.textureIndex >= 0 && slot.textureIndex < model.textures.size())
    {
        result.texture = slot.textureIndex;
        result.sampler = model.textures[slot.textureIndex].samplerIndex;
    }

    return result;
}

void tileUvs(UvTransform& transform, float repeats)
{
    transform.row0 = transform.row0 * repeats;
    transform.row1 = transform.row1 * repeats;
}

GpuMaterialExtensions convertExtensions(const Model& model, const Material& material)
{
    auto result = GpuMaterialExtensions {};
    result.ior = material.ior;

    if (const auto& specular = material.specular)
    {
        result.specular = true;
        result.specularFactor = specular->factor;
        result.specularColourFactor = specular->colourFactor;
    }

    if (const auto& clearcoat = material.clearcoat)
    {
        result.clearcoatFactor = clearcoat->factor;
        result.clearcoatRoughness = clearcoat->roughnessFactor;
        result.clearcoatNormalScale = clearcoat->normalScale;
    }

    if (const auto& transmission = material.transmission)
        result.transmissionFactor = transmission->factor;

    if (const auto& volume = material.volume;
        volume && volume->thicknessFactor > 0.f)
    {
        result.volume = true;
        result.thicknessFactor = volume->thicknessFactor;
        result.attenuationColour = volume->attenuationColour;
        if (std::isfinite(volume->attenuationDistance))
            result.attenuationDistance = volume->attenuationDistance;
    }

    if (const auto& sheen = material.sheen)
    {
        const auto& colour = sheen->colourFactor;
        result.sheen = std::max({colour.x, colour.y, colour.z}) > 0.f;
        result.sheenColourFactor = colour;
        result.sheenRoughness = sheen->roughnessFactor;
    }

    if (const auto& anisotropy = material.anisotropy)
    {
        result.anisotropyStrength = std::clamp(anisotropy->strength, 0.f, 1.f);
        result.anisotropyRotation = anisotropy->rotation;
    }

    if (const auto& iridescence = material.iridescence)
    {
        result.iridescenceFactor = iridescence->factor;
        result.iridescenceIor = iridescence->ior;
        result.iridescenceThicknessMin = iridescence->thicknessMin;
        result.iridescenceThicknessMax = iridescence->thicknessMax;
    }

    result.dispersion = material.dispersion;

    if (const auto& diffuse = material.diffuseTransmission)
    {
        result.diffuseTransmissionFactor = diffuse->factor;
        result.diffuseTransmissionColour = diffuse->colourFactor;
    }

    result.flakes = material.flakes;

    if (const auto& height = material.height)
        result.heightScale = std::max(height->scale, 0.f);

    auto slots = materialMapSlots(material);
    for (int map = 0; map < materialMapCount; ++map)
        result.maps[map] = convertSlot(model, slots[map]);

    result.surface = material.surface;

    if (const auto& detail = material.detail)
    {
        result.detailStrength = detail->strength;
        tileUvs(result.maps[indexOf(MaterialMap::detailNormal)].uvTransform,
                detail->tiling);
    }

    return result;
}

bool hasHashedHair(const Material& material)
{
    return material.surface.model == SurfaceModel::Hair
           && material.surface.hairAlpha == HairAlpha::Hashed;
}

void convertMaterials(const Model& model, GpuModel& result)
{
    result.materials.reserve(model.materials.size());

    for (const auto& material: model.materials)
    {
        auto gpuMat = GpuMaterial {};
        gpuMat.baseColourFactor = material.baseColourFactor;
        gpuMat.baseColour = convertSlot(model, material.baseColourTexture);
        gpuMat.metallicRoughness =
            convertSlot(model, material.metallicRoughnessTexture);
        gpuMat.normal = convertSlot(model, material.normalTexture);
        gpuMat.occlusion = convertSlot(model, material.occlusionTexture);
        gpuMat.emissive = convertSlot(model, material.emissiveTexture);
        gpuMat.emissiveFactor = material.emissiveFactor * material.emissiveStrength;
        gpuMat.metallicFactor = material.metallicFactor;
        gpuMat.roughnessFactor = material.roughnessFactor;
        gpuMat.normalScale = material.normalScale;
        gpuMat.occlusionStrength = material.occlusionStrength;
        gpuMat.alphaMode =
            hasHashedHair(material) ? AlphaMode::Mask : material.alphaMode;
        gpuMat.alphaCutoff = material.alphaCutoff;
        gpuMat.doubleSided = material.doubleSided;
        gpuMat.unlit = material.unlit;
        gpuMat.extensions = convertExtensions(model, material);
        result.materials.add(gpuMat);
    }
}

bool sameLayout(const MaterialMapLayout& a, const MaterialMapLayout& b)
{
    return a.textures == b.textures && a.width == b.width && a.height == b.height;
}

// One array per distinct set of maps, shared by the materials that use it.
void uploadMaterialMaps(GPU::Device& device, const Model& model, GpuModel& result)
{
    result.fallbackMaterialMaps.emplace(makeFallbackMaterialMapArray(device));
    auto layouts = Vector<MaterialMapLayout> {};

    for (int i = 0; i < result.materials.size(); ++i)
    {
        auto layout = materialMapLayout(model, model.materials[i]);
        if (layout.empty())
            continue;

        auto& extensions = result.materials[i].extensions;
        for (int map = 0; map < materialMapCount; ++map)
            extensions.maps[map].layer = layout.layers[map];

        auto existing = std::find_if(layouts.begin(),
                                     layouts.end(),
                                     [&](const MaterialMapLayout& other)
                                     { return sameLayout(other, layout); });

        if (existing != layouts.end())
        {
            extensions.mapArray = static_cast<int>(existing - layouts.begin());
            continue;
        }

        extensions.mapArray = layouts.size();
        result.materialMaps.add(makeMaterialMapArray(device, model, layout));
        layouts.add(std::move(layout));
    }
}

float weightSum(const Vec4& weights)
{
    return weights.x + weights.y + weights.z + weights.w;
}

bool hasSkinWeights(const Primitive& primitive)
{
    return std::any_of(primitive.vertices.begin(),
                       primitive.vertices.end(),
                       [](const Vertex& v) { return weightSum(v.weights) > 0.f; });
}

Vec4 normalisedWeights(const Vec4& weights)
{
    auto sum = weightSum(weights);
    return sum > 0.f ? weights * (1.f / sum) : weights;
}

GpuVertex toGpuVertex(const Vertex& v, bool skinned)
{
    auto gv = GpuVertex {};
    gv.position = v.position;
    gv.normal = v.normal;
    gv.tangent = v.tangent;
    gv.uv0 = v.uv0;
    gv.uv1 = v.uv1;
    gv.colour = v.colour;

    if (skinned)
    {
        for (int i = 0; i < 4; ++i)
            gv.joints.values[i] = v.joints[i];

        gv.weights = normalisedWeights(v.weights);
    }

    return gv;
}

int jointCountOf(const Primitive& primitive)
{
    auto highest = -1;

    for (const auto& v: primitive.vertices)
    {
        for (auto joint: v.joints)
            highest = std::max(highest, static_cast<int>(joint));
    }

    return highest + 1;
}

Vec4 deltaAt(const Vector<Vec3>& deltas, int vertex)
{
    if (vertex >= deltas.size())
        return {};

    const auto& delta = deltas[vertex];
    return {delta.x, delta.y, delta.z, 0.f};
}

void uploadMorphTargets(GPU::Device& device,
                        const Primitive& primitive,
                        GpuPrimitive& gpuPrim)
{
    const auto& targets = primitive.morphTargets;

    if (targets.empty())
        return;

    auto vertexCount = static_cast<int>(primitive.vertices.size());
    auto deltas = Vector<GpuMorphDelta> {};
    deltas.reserve(vertexCount * targets.size());

    for (int vertex = 0; vertex < vertexCount; ++vertex)
    {
        for (const auto& target: targets)
        {
            deltas.add(GpuMorphDelta {deltaAt(target.positions, vertex),
                                      deltaAt(target.normals, vertex),
                                      deltaAt(target.tangents, vertex)});
        }
    }

    gpuPrim.morphDeltaBuffer.emplace(
        device.makeBuffer(deltas, GPU::BufferUsage::Storage));
    gpuPrim.morphTargetCount = static_cast<int>(targets.size());
}

GPU::IndexFormat indexFormatFor(const GpuPrimitive& primitive)
{
    return primitive.vertexCount <= 65535 ? GPU::IndexFormat::UInt16
                                          : GPU::IndexFormat::UInt32;
}

GPU::Buffer uploadIndices(GPU::Device& device,
                          const Vector<std::uint32_t>& indices,
                          GPU::IndexFormat format)
{
    if (format == GPU::IndexFormat::UInt32)
        return device.makeBuffer(indices, GPU::BufferUsage::Index);

    auto indices16 = Vector<std::uint16_t> {};
    indices16.reserve(indices.size());

    for (auto index: indices)
        indices16.add(static_cast<std::uint16_t>(index));

    return device.makeBuffer(indices16, GPU::BufferUsage::Index);
}

SurfaceModel surfaceModelOf(const Model& model, const Primitive& primitive)
{
    auto index = primitive.materialIndex;
    return index >= 0 && index < model.materials.size()
               ? model.materials[index].surface.model
               : SurfaceModel::Standard;
}

// What GpuVertex::curvature holds for the primitive's material, empty for none.
Vector<float> surfaceShapes(const Model& model, const Primitive& primitive)
{
    switch (surfaceModelOf(model, primitive))
    {
        case SurfaceModel::Skin:
            return vertexCurvatures(primitive);
        case SurfaceModel::Eye:
            return eyeTilts(primitive);
        default:
            return {};
    }
}

GpuPrimitive uploadPrimitive(GPU::Device& device,
                             const Model& model,
                             const Primitive& primitive)
{
    auto gpuPrim = GpuPrimitive {};
    gpuPrim.topology = toTopology(primitive.topology);
    gpuPrim.materialIndex = primitive.materialIndex;
    gpuPrim.bounds = primitive.bounds;

    if (primitive.vertices.empty())
        return gpuPrim;

    gpuPrim.skinned = hasSkinWeights(primitive);

    if (gpuPrim.skinned)
        gpuPrim.jointCount = jointCountOf(primitive);

    auto vertices = Vector<GpuVertex> {};
    vertices.reserve(primitive.vertices.size());

    for (const auto& v: primitive.vertices)
    {
        vertices.add(toGpuVertex(v, gpuPrim.skinned));
        gpuPrim.bounds.include(v.position);
    }

    auto shapes = surfaceShapes(model, primitive);

    for (int i = 0; i < shapes.size(); ++i)
        vertices[i].curvature = shapes[i];

    gpuPrim.vertexBuffer.emplace(
        device.makeBuffer(vertices, GPU::BufferUsage::Vertex));
    gpuPrim.vertexCount = static_cast<int>(vertices.size());
    uploadMorphTargets(device, primitive, gpuPrim);

    if (!primitive.indices.empty())
    {
        gpuPrim.indexFormat = indexFormatFor(gpuPrim);
        gpuPrim.indexBuffer.emplace(
            uploadIndices(device, primitive.indices, gpuPrim.indexFormat));
        gpuPrim.indexCount = static_cast<int>(primitive.indices.size());
    }

    return gpuPrim;
}

// A pose or a morph moves vertices that a simplification in the rest pose has
// already judged, so those stay as they are.
bool canBeCoarser(const GpuPrimitive& primitive)
{
    return !primitive.skinned && !primitive.hasMorphTargets();
}

void uploadCoarserLevels(GPU::Device& device,
                         const Model& model,
                         const UploadSettings& settings,
                         GpuModel& result)
{
    constexpr auto mostCoarser = static_cast<std::size_t>(mostDetailLevels - 1);

    struct Simplified
    {
        const Primitive* source = nullptr;
        GpuPrimitive* target = nullptr;
        Vector<CoarserIndices> levels;
    };

    const auto& shares = settings.coarserDetailShares;
    auto wanted =
        Span<const float> {shares.data(), std::min(shares.getSize(), mostCoarser)};
    auto work = Vector<Simplified> {};

    if (wanted.empty())
        return;

    for (int mesh = 0; mesh < model.meshes.size(); ++mesh)
        for (int i = 0; i < model.meshes[mesh].primitives.size(); ++i)
            if (canBeCoarser(result.meshes[mesh].primitives[i]))
                work.add({&model.meshes[mesh].primitives[i],
                          &result.meshes[mesh].primitives[i],
                          {}});

    forEachConcurrently(work.size(),
                        [&](int i)
                        {
                            work[i].levels = makeCoarserIndices(
                                *work[i].source, wanted, settings.simplification);
                        });

    for (auto& simplified: work)
        for (const auto& level: simplified.levels)
        {
            auto format = indexFormatFor(*simplified.target);
            simplified.target->coarserLevels.add(
                {uploadIndices(device, level.indices, format),
                 level.indices.size(),
                 format,
                 level.error});
        }
}

void uploadMeshes(GPU::Device& device, const Model& model, GpuModel& result)
{
    result.meshes.reserve(model.meshes.size());

    for (const auto& mesh: model.meshes)
    {
        auto gpuMesh = GpuMesh {};
        gpuMesh.bounds = mesh.bounds;
        gpuMesh.defaultWeights = mesh.weights;
        gpuMesh.primitives.reserve(mesh.primitives.size());

        for (const auto& primitive: mesh.primitives)
            gpuMesh.primitives.add(uploadPrimitive(device, model, primitive));

        result.meshes.add(std::move(gpuMesh));
    }
}

Vector<Mat4> restPaletteOf(const Model& model,
                           const Vector<Mat4>& restWorlds,
                           const GpuMesh& mesh,
                           int nodeIndex)
{
    auto skinIndex = model.nodes[nodeIndex].skinIndex;
    auto palette = jointMatrices(model, skinIndex, restWorlds, nodeIndex);

    for (const auto& primitive: mesh.primitives)
    {
        while (palette.size() < primitive.jointCount)
            palette.add(Mat4 {});
    }

    return palette;
}

Bounds skinnedBounds(const GpuMesh& mesh,
                     const Mat4& worldMatrix,
                     const Vector<Mat4>& palette)
{
    auto bounds = Bounds {};

    for (const auto& joint: palette)
        bounds.include(mesh.bounds.transformed(worldMatrix * joint));

    return bounds;
}

Vector<float> defaultMorphWeights(const Node& node, const GpuMesh& mesh)
{
    return node.weights.empty() ? mesh.defaultWeights : node.weights;
}

Vector<InstanceBatch>
    batchInstances(GPU::Device& device, const Node& node, GpuModel& result)
{
    auto batches = Vector<InstanceBatch> {};

    if (node.instances.empty())
        return batches;

    auto kept = InstanceBatch {};
    auto mirrored = InstanceBatch {};
    mirrored.mirrored = true;

    for (const auto& local: instanceMatrices(node))
    {
        auto& batch = local.linearDeterminant() < 0.f ? mirrored : kept;
        batch.matrices.add(local);
    }

    for (auto* batch: {&kept, &mirrored})
    {
        if (batch->matrices.empty())
            continue;

        for (const auto& local: batch->matrices)
            batch->placements.add(0, local);

        batch->transforms = static_cast<int>(result.instanceBuffers.size());
        result.instanceBuffers.add(device.makeBuffer(
            batch->placements.instancesOf(0).transforms, GPU::BufferUsage::Vertex));
        batches.add(std::move(*batch));
    }

    return batches;
}

void collectDrawInstances(GPU::Device& device, const Model& model, GpuModel& result)
{
    auto restWorlds = worldMatrices(model);

    // An instanced node is one draw instance whose batches carry its
    // instances, drawn by instanced draws.
    auto addNode = [&](int nodeIndex, const Mat4& nodeWorld)
    {
        const auto& node = model.nodes[nodeIndex];

        if (node.meshIndex < 0 || node.meshIndex >= result.meshes.size())
            return;

        const auto& mesh = result.meshes[node.meshIndex];
        auto det = nodeWorld.linearDeterminant();
        auto instance = DrawInstance {};
        instance.nodeIndex = nodeIndex;
        instance.meshIndex = node.meshIndex;
        instance.skinIndex = node.skinIndex;
        instance.worldMatrix = nodeWorld;
        instance.normalMatrix = normalMatrixFor(nodeWorld);
        instance.mirrored = det < 0.f;
        instance.morphWeights = defaultMorphWeights(node, mesh);
        instance.instanceBatches = batchInstances(device, node, result);

        auto skinned = node.skinIndex >= 0 && node.skinIndex < model.skins.size();

        if (skinned)
            instance.restPalette = restPaletteOf(model, restWorlds, mesh, nodeIndex);

        for (const auto& local: instanceMatrices(node))
        {
            auto worldMatrix = nodeWorld * local;
            result.bounds.include(
                skinned ? skinnedBounds(mesh, worldMatrix, instance.restPalette)
                        : mesh.bounds.transformed(worldMatrix));
        }

        result.instances.add(std::move(instance));
    };

    visitSceneNodes(model, addNode);

    if (model.nodes.empty() && !result.meshes.empty())
    {
        for (int i = 0; i < result.meshes.size(); ++i)
        {
            auto instance = DrawInstance {};
            instance.meshIndex = i;
            result.instances.add(std::move(instance));
            result.bounds.include(result.meshes[i].bounds);
        }
    }

    if (result.bounds.empty() && !model.bounds.empty())
        result.bounds = model.bounds;
}

std::uint64_t nextUploadId()
{
    static auto uploads = std::atomic<std::uint64_t> {0};
    return ++uploads;
}
} // namespace

GpuModel GpuModel::upload(const Model& model, const UploadSettings& settings)
{
    auto& device = GPU::Device::shared();

    if (!device.isValid())
        return {};

    auto result = GpuModel {};
    result.uploadId = nextUploadId();
    result.fallbackWhiteTexture.emplace(makeFallbackWhiteTexture(device));
    result.fallbackWhiteCube.emplace(makeFallbackWhiteCube(device));
    result.defaultSampler = makeDefaultSampler(device);

    uploadSamplers(device, model, result);
    uploadTextures(device, model, result);
    convertMaterials(model, result);
    uploadMaterialMaps(device, model, result);
    uploadMeshes(device, model, result);
    uploadCoarserLevels(device, model, settings, result);
    collectDrawInstances(device, model, result);
    result.traceGeometry = makeTraceGeometry(model, result);
    uploadLights(device, model, result);
    result.fallbackStorageBuffer.emplace(makeFallbackStorageBuffer(device));
    result.identityInstanceBuffer.emplace(makeIdentityInstanceBuffer(device));
    result.shadingTables.emplace(makeShadingTableBuffer(device));

    return result;
}

bool GpuModel::isValid() const
{
    return fallbackWhiteTexture.has_value() && fallbackWhiteTexture->isValid()
           && fallbackWhiteCube.has_value() && fallbackWhiteCube->isValid()
           && fallbackMaterialMaps.has_value() && fallbackMaterialMaps->isValid()
           && lightBuffer.has_value() && lightBuffer->isValid()
           && fallbackStorageBuffer.has_value() && fallbackStorageBuffer->isValid()
           && identityInstanceBuffer.has_value() && identityInstanceBuffer->isValid()
           && shadingTables.has_value() && shadingTables->isValid()
           && defaultSampler.isValid();
}

void setEmissiveFactor(GpuModel& model,
                       int materialIndex,
                       const Vec3& factor,
                       float reflectedScale)
{
    if (materialIndex < 0 || materialIndex >= model.materials.size())
        return;

    model.materials[materialIndex].emissiveFactor = factor;

    auto& traced = model.traceGeometry;

    if (materialIndex >= traced.emissiveAverages.size())
        return;

    auto reflected =
        factor * traced.emissiveAverages[materialIndex] * reflectedScale;

    for (int i = 0; i < traced.sourceMaterials.size(); ++i)
        if (traced.sourceMaterials[i] == materialIndex)
            traced.materials[i].emissive = reflected;
}

bool hasTexture(const GpuModel& model, const GpuTextureSlot& slot)
{
    return slot.texture >= 0 && slot.texture < model.textures.size()
           && model.textures[slot.texture].isValid();
}

const GPU::Sampler& samplerFor(const GpuModel& model, const GpuTextureSlot& slot)
{
    auto valid = slot.sampler >= 0 && slot.sampler < model.samplers.size()
                 && model.samplers[slot.sampler].isValid();
    return valid ? model.samplers[slot.sampler] : model.defaultSampler;
}

bool hasMaterialMapArray(const GpuModel& model,
                         const GpuMaterialExtensions& extensions)
{
    auto index = extensions.mapArray;
    return index >= 0 && index < model.materialMaps.size()
           && model.materialMaps[index].isValid();
}

const GPU::Texture& materialMapArrayFor(const GpuModel& model,
                                        const GpuMaterialExtensions& extensions)
{
    return hasMaterialMapArray(model, extensions)
               ? model.materialMaps[extensions.mapArray]
               : *model.fallbackMaterialMaps;
}

void setInstanceTransforms(GPU::ShaderProgram& program,
                           const GpuModel& model,
                           const InstanceBatch* batch)
{
    if (batch != nullptr && batch->transforms >= 0
        && batch->transforms < model.instanceBuffers.size())
        program.setInstanceBuffer(Blocks::instanceTransformSlot,
                                  model.instanceBuffers[batch->transforms],
                                  batch->count());
    else
        program.setInstanceBuffer(
            Blocks::instanceTransformSlot, *model.identityInstanceBuffer, 1);
}

namespace
{
bool isIndexed(const GpuPrimitive& primitive)
{
    return primitive.indexCount > 0 && primitive.indexBuffer.has_value()
           && primitive.indexBuffer->isValid();
}

void drawBoundInstances(GPU::RenderPass& pass,
                        const GpuPrimitive& primitive,
                        int count,
                        int level)
{
    if (level > 0)
    {
        const auto& coarser = primitive.coarserLevels[level - 1];
        pass.drawIndexedInstanced(
            coarser.indexBuffer, coarser.indexCount, count, coarser.indexFormat);
    }
    else if (isIndexed(primitive))
        pass.drawIndexedInstanced(*primitive.indexBuffer,
                                  primitive.indexCount,
                                  count,
                                  primitive.indexFormat);
    else
        pass.drawInstanced(primitive.vertexCount, count);
}
} // namespace

void drawPrimitive(GPU::RenderPass& pass,
                   GPU::ShaderProgram& program,
                   const GpuPrimitive& primitive,
                   const InstanceBatch* batch,
                   int level)
{
    program.bindInstances(pass);

    if (batch != nullptr)
        drawBoundInstances(pass, primitive, batch->count(), level);
    else if (level > 0)
    {
        const auto& coarser = primitive.coarserLevels[level - 1];
        pass.drawIndexed(
            coarser.indexBuffer, coarser.indexCount, coarser.indexFormat);
    }
    else if (isIndexed(primitive))
        pass.drawIndexed(
            *primitive.indexBuffer, primitive.indexCount, primitive.indexFormat);
    else
        pass.draw(primitive.vertexCount);
}

void drawPrimitive(GPU::RenderPass& pass,
                   GPU::ShaderProgram& program,
                   const GpuPrimitive& primitive,
                   const GPU::BufferRange& transforms,
                   int count,
                   int level)
{
    program.bindInstances(pass);
    pass.setVertexBuffer(transforms, Blocks::instanceTransformSlot);
    drawBoundInstances(pass, primitive, count, level);
}

int GpuPrimitive::levelWithin(float error) const
{
    auto level = 0;

    while (level < coarserLevels.size() && coarserLevels[level].error <= error)
        ++level;

    return level;
}

int InstanceBatch::count() const
{
    return static_cast<int>(matrices.size());
}

bool DrawInstance::isSkinned() const
{
    return skinIndex >= 0 && !restPalette.empty();
}

bool DrawInstance::isInstanced() const
{
    return !instanceBatches.empty();
}

int DrawInstance::instanceCount() const
{
    auto count = 0;

    for (const auto& batch: instanceBatches)
        count += batch.count();

    return std::max(count, 1);
}

bool GpuPrimitive::hasMorphTargets() const
{
    return morphTargetCount > 0 && morphDeltaBuffer.has_value()
           && morphDeltaBuffer->isValid();
}
} // namespace EACPModels::Render
