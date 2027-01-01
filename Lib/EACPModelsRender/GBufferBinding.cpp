#include "GBufferBinding.h"

#include "BindingPacking.h"
#include "Deformation.h"
#include "Shaders/GBufferShader.h"

namespace EACPModels::Render
{
namespace
{
const GPU::Texture& textureOf(const GpuModel& model, const GpuTextureSlot& slot)
{
    return hasTexture(model, slot) ? model.textures[slot.texture]
                                   : *model.fallbackWhiteTexture;
}

bool isMasked(const GpuMaterial& material)
{
    return material.alphaMode == AlphaMode::Mask;
}
} // namespace

GBufferFeatures gBufferFeaturesFor(const GpuModel& model,
                                   const GpuMaterial& material,
                                   const GpuPrimitive& primitive,
                                   bool skinned,
                                   bool instanced)
{
    auto features = GBufferFeatures {};
    features.baseColourTexture =
        isMasked(material) && hasTexture(model, material.baseColour);
    features.metallicRoughnessTexture =
        hasTexture(model, material.metallicRoughness);
    features.alphaMasked = isMasked(material);
    features.skinning = skinned;
    features.morphTargets = primitive.hasMorphTargets();
    features.instances = instanced;
    features.parallax = material.extensions.hasParallax();
    features.hair = isMasked(material) && !material.unlit
                    && material.extensions.surface.model == SurfaceModel::Hair;
    return features;
}

void bindGBufferMaterial(GBufferShader& shader,
                         const GpuModel& model,
                         const GpuMaterial& material,
                         const GpuPrimitive& primitive,
                         std::optional<int> hairAlphaFrame)
{
    const auto& base = material.baseColour;
    const auto& baseRows = base.uvTransform;
    auto parameters = Array<float, 16> {};
    setColumn(parameters, 0, material.baseColourFactor);
    setColumn(
        parameters,
        1,
        {baseRows.row0.x, baseRows.row0.y, baseRows.row0.z, texCoordSet(base)});
    setColumn(parameters,
              2,
              {baseRows.row1.x,
               baseRows.row1.y,
               baseRows.row1.z,
               hairAlphaStep(material.extensions.surface, hairAlphaFrame)});
    setColumn(parameters,
              3,
              {isMasked(material) ? material.alphaCutoff : 0.f,
               static_cast<float>(primitive.morphTargetCount),
               material.roughnessFactor,
               material.extensions.heightScale});
    shader.parameters = parameters;

    const auto& roughness = material.metallicRoughness;
    const auto& roughnessRows = roughness.uvTransform;
    shader.roughnessUv = Array<float, 8> {roughnessRows.row0.x,
                                          roughnessRows.row0.y,
                                          roughnessRows.row0.z,
                                          texCoordSet(roughness),
                                          roughnessRows.row1.x,
                                          roughnessRows.row1.y,
                                          roughnessRows.row1.z,
                                          0.f};

    shader.baseColourSampler = samplerFor(model, base);
    const auto& baseTexture = textureOf(model, base);
    shader.baseColourTexture = baseTexture;
    shader.baseColourSize =
        Array<float, 2> {static_cast<float>(baseTexture.width()),
                         static_cast<float>(baseTexture.height())};
    shader.metallicRoughnessSampler = samplerFor(model, roughness);
    shader.metallicRoughnessTexture = textureOf(model, roughness);

    const auto& extensions = material.extensions;
    const auto& height = extensions.maps[indexOf(MaterialMap::height)];
    const auto& heightRows = height.uvTransform;
    auto heightLayer = hasMaterialMapArray(model, extensions)
                           ? static_cast<float>(height.layer)
                           : -1.f;
    shader.heightUv = Array<float, 8> {heightRows.row0.x,
                                       heightRows.row0.y,
                                       heightRows.row0.z,
                                       texCoordSet(height),
                                       heightRows.row1.x,
                                       heightRows.row1.y,
                                       heightRows.row1.z,
                                       heightLayer};
    shader.heightMaps = materialMapArrayFor(model, extensions);
}

void bindGBufferJointMatrices(GBufferShader& shader,
                              const GpuModel& model,
                              const std::optional<GPU::BufferRange>& current,
                              const std::optional<GPU::BufferRange>& previous)
{
    if (current.has_value())
    {
        shader.jointMatrices = *current;
        shader.previousJointMatrices = previous.value_or(*current);
        return;
    }

    shader.jointMatrices = *model.fallbackStorageBuffer;
    shader.previousJointMatrices = *model.fallbackStorageBuffer;
}

void bindGBufferMorphTargets(GBufferShader& shader,
                             const GpuModel& model,
                             const GpuPrimitive& primitive,
                             Span<const float> weights)
{
    auto packed = Array<float, 16> {};

    if (!primitive.hasMorphTargets())
    {
        shader.morphDeltas = *model.fallbackStorageBuffer;
        shader.morphWeights = packed;
        return;
    }

    auto active = selectActiveMorphTargets(weights, primitive.morphTargetCount);

    for (int slot = 0; slot < active.size(); ++slot)
    {
        packed[slot] = active[slot].weight;
        packed[maxActiveMorphTargets + slot] =
            static_cast<float>(active[slot].target);
    }

    shader.morphDeltas = *primitive.morphDeltaBuffer;
    shader.morphWeights = packed;
}
} // namespace EACPModels::Render
