#include "PbrBinding.h"

#include "BindingPacking.h"
#include "Shaders/PbrShader.h"
#include "Transmission/SceneColour.h"

#include <EACPModelsBlocks/Program/VectorPacking.h>

#include <algorithm>
#include <cstdint>

namespace EACPModels::Render
{
namespace
{
using HostVec3 = GPU::StructHostValue<GPU::Float3>;

HostVec3 hostVec3(const Vec3& value)
{
    return HostVec3 {value.x, value.y, value.z};
}

const GPU::Texture& textureFor(const GpuModel& model, const GpuTextureSlot& slot)
{
    return hasTexture(model, slot) ? model.textures[slot.texture]
                                   : *model.fallbackWhiteTexture;
}

void bindSlot(GPU::Uniform<GPU::SamplerBinding>& sampler,
              GPU::Uniform<GPU::Texture2D>& texture,
              const GpuModel& model,
              const GpuTextureSlot& slot)
{
    sampler = samplerFor(model, slot);
    texture = textureFor(model, slot);
}

void setColumn(float* columns, int column, const Vec3& xyz, float w)
{
    auto* at = columns + column * 4;
    at[0] = xyz.x;
    at[1] = xyz.y;
    at[2] = xyz.z;
    at[3] = w;
}

void setColumn(float* columns, int column, const Vec4& value)
{
    setColumn(columns, column, {value.x, value.y, value.z}, value.w);
}

void setUvRows(Array<float, 16>& rows0,
               Array<float, 16>& rows1,
               int column,
               const GpuTextureSlot& slot)
{
    setColumn(rows0.data(), column, slot.uvTransform.row0, texCoordSet(slot));
    setColumn(rows1.data(), column, slot.uvTransform.row1, 0.f);
}

float lightRecordKind(LightType type)
{
    switch (type)
    {
        case LightType::Directional:
            return 0.f;
        case LightType::Point:
            return 1.f;
        case LightType::Spot:
            return 2.f;
        case LightType::Rect:
            return 3.f;
    }

    return 1.f;
}

void bindMaterialExtensions(PbrShader& shader,
                            const GpuModel& model,
                            const GpuMaterialExtensions& extensions,
                            const GPU::Texture& baseColour,
                            float worldUnitsPerMetre,
                            std::optional<int> hairAlphaFrame)
{
    auto factors = Array<float, 16> {};
    setColumn(factors.data(),
              0,
              extensions.specularColourFactor,
              extensions.specularFactor);
    setColumn(
        factors.data(),
        1,
        {extensions.ior, extensions.clearcoatFactor, extensions.clearcoatRoughness},
        extensions.clearcoatNormalScale);
    setColumn(factors.data(),
              2,
              {extensions.transmissionFactor,
               extensions.thicknessFactor,
               extensions.attenuationDistance},
              0.f);
    setColumn(factors.data(), 3, extensions.attenuationColour, 0.f);
    shader.materialExtensions = factors;

    auto layers = Array<float, 16> {};
    setColumn(
        layers.data(), 0, extensions.sheenColourFactor, extensions.sheenRoughness);
    setColumn(layers.data(),
              1,
              {extensions.iridescenceFactor,
               extensions.iridescenceIor,
               extensions.iridescenceThicknessMin},
              extensions.iridescenceThicknessMax);
    setColumn(layers.data(),
              2,
              extensions.diffuseTransmissionColour,
              extensions.diffuseTransmissionFactor);
    setColumn(layers.data(),
              3,
              {extensions.anisotropyStrength,
               extensions.anisotropyRotation,
               extensions.dispersion},
              extensions.heightScale);
    shader.materialLayers = layers;

    auto flakes = Array<float, 8> {};
    if (const auto& layer = extensions.flakes)
    {
        setColumn(flakes.data(), 0, layer->colour, layer->coverage);
        setColumn(flakes.data(), 1, {layer->roughness, layer->density, 0.f}, 0.f);
    }
    shader.flakeParameters = flakes;

    const auto& surface = extensions.surface;
    auto surfaceParameters = Array<float, 16> {};
    setColumn(surfaceParameters.data(),
              0,
              surface.skinScatterRadius,
              surface.skinSecondRoughnessScale);
    setColumn(surfaceParameters.data(),
              1,
              {surface.eyeIrisRadius,
               surface.hairShift,
               surface.hairAlpha == HairAlpha::Hashed ? 1.f : 0.f},
              extensions.detailStrength);
    setColumn(surfaceParameters.data(),
              2,
              {worldUnitsPerMetre,
               hairAlphaStep(surface, hairAlphaFrame),
               static_cast<float>(baseColour.width())},
              static_cast<float>(baseColour.height()));
    shader.surfaceParameters = surfaceParameters;

    const auto& maps = materialMapArrayFor(model, extensions);
    auto usesArray = hasMaterialMapArray(model, extensions);
    auto uvs = Array<Array<float, 16>, materialMapUvMatrices> {};

    for (int map = 0; map < materialMapCount; ++map)
    {
        const auto& slot = extensions.maps[map];
        auto layer = usesArray ? static_cast<float>(slot.layer) : -1.f;
        auto* columns = uvs[map / 2].data();
        auto first = (map % 2) * 2;
        setColumn(columns, first, slot.uvTransform.row0, texCoordSet(slot));
        setColumn(columns, first + 1, slot.uvTransform.row1, layer);
    }

    shader.materialMapUvs0 = uvs[0];
    shader.materialMapUvs1 = uvs[1];
    shader.materialMapUvs2 = uvs[2];
    shader.materialMapUvs3 = uvs[3];
    shader.materialMapUvs4 = uvs[4];
    shader.materialMapUvs5 = uvs[5];
    shader.materialMapUvs6 = uvs[6];
    shader.materialMapUvs7 = uvs[7];
    shader.materialMaps = maps;
}

Vec3 scaledCoefficient(const IrradianceSH& sh, int index, float intensity)
{
    const auto& coefficient = sh.coefficients[index];
    return Vec3 {coefficient.x, coefficient.y, coefficient.z} * intensity;
}
} // namespace

bool needsDisplayEncode(GPU::PixelFormat colorFormat)
{
    return colorFormat == GPU::PixelFormat::BGRA8Unorm
           || colorFormat == GPU::PixelFormat::RGBA8Unorm;
}

PbrFeatures pbrFeaturesFor(const GpuModel& model,
                           const GpuMaterial& material,
                           const PbrEnvironment& environment,
                           GPU::PixelFormat colorFormat,
                           bool forceUnlit)
{
    auto features = PbrFeatures {};
    features.baseColourTexture = hasTexture(model, material.baseColour);
    features.metallicRoughnessTexture =
        hasTexture(model, material.metallicRoughness);
    features.normalTexture = hasTexture(model, material.normal);
    features.occlusionTexture = hasTexture(model, material.occlusion);
    features.emissiveTexture = hasTexture(model, material.emissive);
    features.unlit = forceUnlit || material.unlit;
    features.specularEnvironment = environment.hasSpecular();
    features.encodeForDisplay = needsDisplayEncode(colorFormat);

    if (features.unlit)
        return features;

    features.localLighting = environment.local.hasSpecular();

    const auto& extensions = material.extensions;
    features.specularExtension = extensions.specular;
    features.clearcoat = extensions.hasClearcoat();
    features.transmission = extensions.hasTransmission();
    features.volume = extensions.hasVolume();
    features.sheen = extensions.hasSheen();
    features.anisotropy = extensions.hasAnisotropy();
    features.iridescence = extensions.hasIridescence();
    features.dispersion = extensions.hasDispersion();
    features.diffuseTransmission = extensions.hasDiffuseTransmission();
    features.flakes = extensions.hasFlakes();
    features.parallax = extensions.hasParallax();
    features.surfaceModel = extensions.surface.model;

    // The strands' own shading takes these layers' place.
    if (features.surfaceModel == SurfaceModel::Hair)
    {
        features.anisotropy = false;
        features.diffuseTransmission = false;
    }

    return features;
}

void bindMaterial(PbrShader& shader,
                  const GpuModel& model,
                  const GpuMaterial& material,
                  int morphTargetCount,
                  const SpecularAntialiasing& specularAntialiasing,
                  float resolveWeight,
                  float worldUnitsPerMetre,
                  std::optional<int> hairAlphaFrame)
{
    auto alphaCutoff =
        material.alphaMode == AlphaMode::Mask ? material.alphaCutoff : 0.f;
    auto parameters = Array<float, 16> {};
    setColumn(parameters.data(), 0, material.baseColourFactor);
    setColumn(
        parameters.data(),
        1,
        {material.metallicFactor, material.roughnessFactor, material.normalScale},
        material.occlusionStrength);
    setColumn(parameters.data(), 2, material.emissiveFactor, alphaCutoff);
    auto antialiasing = specularAntialiasing.isOn() ? specularAntialiasing
                                                    : SpecularAntialiasing::off();
    setColumn(parameters.data(),
              3,
              {static_cast<float>(morphTargetCount),
               antialiasing.variance,
               antialiasing.threshold},
              std::max(resolveWeight, 0.f));
    shader.materialParameters = parameters;

    auto rows0 = Array<float, 16> {};
    auto rows1 = Array<float, 16> {};
    setUvRows(rows0, rows1, 0, material.baseColour);
    setUvRows(rows0, rows1, 1, material.metallicRoughness);
    setUvRows(rows0, rows1, 2, material.normal);
    setUvRows(rows0, rows1, 3, material.occlusion);
    shader.uvRow0s = rows0;
    shader.uvRow1s = rows1;

    auto emissiveRows = Array<float, 8> {};
    const auto& emissive = material.emissive;
    setColumn(
        emissiveRows.data(), 0, emissive.uvTransform.row0, texCoordSet(emissive));
    setColumn(emissiveRows.data(), 1, emissive.uvTransform.row1, 0.f);
    shader.emissiveUv = emissiveRows;

    bindSlot(shader.baseColourSampler,
             shader.baseColourTexture,
             model,
             material.baseColour);
    bindSlot(shader.metallicRoughnessSampler,
             shader.metallicRoughnessTexture,
             model,
             material.metallicRoughness);
    bindSlot(shader.normalSampler, shader.normalTexture, model, material.normal);
    bindSlot(
        shader.occlusionSampler, shader.occlusionTexture, model, material.occlusion);
    bindSlot(
        shader.emissiveSampler, shader.emissiveTexture, model, material.emissive);
    bindMaterialExtensions(shader,
                           model,
                           material.extensions,
                           textureFor(model, material.baseColour),
                           worldUnitsPerMetre,
                           hairAlphaFrame);
}

void bindLights(PbrShader& shader, const GpuModel& model, float lightCutoff)
{
    shader.lightCutoff = std::max(lightCutoff, 0.f);
    shader.lights = *model.lightBuffer;
    shader.lightCount = static_cast<std::uint32_t>(model.lights.size());
    shader.shadingTables = *model.shadingTables;
}

void bindSceneColour(PbrShader& shader,
                     const GpuModel& model,
                     const SceneColourPyramid* scene)
{
    const auto* pyramid = scene != nullptr ? scene->buffer() : nullptr;

    if (pyramid == nullptr)
    {
        shader.sceneColour = *model.fallbackStorageBuffer;
        shader.sceneColourInfo = Vec4 {};
        return;
    }

    shader.sceneColour = *pyramid;
    shader.sceneColourInfo = Vec4 {
        1.f, static_cast<float>(scene->levelCount()), scene->baseWidthLog2(), 0.f};
}

void bindJointMatrices(PbrShader& shader, const GPU::BufferRange& palette)
{
    shader.jointMatrices = palette;
}

void bindNoJointMatrices(PbrShader& shader, const GpuModel& model)
{
    shader.jointMatrices = *model.fallbackStorageBuffer;
}

void bindMorphTargets(PbrShader& shader,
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

namespace
{
bool isStrictlyInside(const Bounds& bounds, const Vec3& point)
{
    const auto& low = bounds.minimum;
    const auto& high = bounds.maximum;
    return point.x > low.x && point.x < high.x && point.y > low.y && point.y < high.y
           && point.z > low.z && point.z < high.z;
}

void bindLocalLighting(PbrShader& shader, const LocalLighting& local)
{
    constexpr auto fadeShareOfRoom = 0.1f;

    auto size = local.roomBounds.size();
    auto smallestSide = std::min({size.x, size.y, size.z});
    auto isProjected = isStrictlyInside(local.roomBounds, local.origin);
    auto room = isProjected ? local.roomBounds : Bounds {local.origin, local.origin};
    auto fadePerUnit = isProjected ? 1.f / (smallestSide * fadeShareOfRoom) : 0.f;

    shader.localLightingOrigin =
        Blocks::withW(local.origin, isProjected ? 1.f : 0.f);
    shader.localLightingMinimum = Blocks::withW(room.minimum, 0.f);
    shader.localLightingMaximum = Blocks::withW(room.maximum, fadePerUnit);
}

const GPU::Texture& specularCubeFor(const GpuModel& model,
                                    const PbrEnvironment& environment)
{
    if (environment.local.hasSpecular())
        return *environment.local.specularCube;

    return environment.hasSpecular() ? *environment.specularCube
                                     : *model.fallbackWhiteCube;
}

float specularMaxLevelOf(const PbrEnvironment& environment)
{
    if (environment.local.hasSpecular())
        return environment.local.specularMaxLevel;

    return environment.hasSpecular() ? environment.specularMaxLevel : 0.f;
}

float specularScaleOf(const PbrEnvironment& environment)
{
    return environment.local.hasSpecular() ? 1.f : environment.specularIntensity();
}
} // namespace

void bindEnvironment(PbrShader& shader,
                     const GpuModel& model,
                     const PbrEnvironment& environment)
{
    const auto& sh = environment.irradiance;
    auto intensity = environment.intensity;
    auto maxLevel = specularMaxLevelOf(environment);
    auto last = scaledCoefficient(sh, 8, intensity);

    auto low = Array<float, 16> {};
    setColumn(low.data(), 0, scaledCoefficient(sh, 0, intensity), last.x);
    setColumn(low.data(), 1, scaledCoefficient(sh, 1, intensity), last.y);
    setColumn(low.data(), 2, scaledCoefficient(sh, 2, intensity), last.z);
    setColumn(low.data(), 3, scaledCoefficient(sh, 3, intensity), maxLevel);
    shader.irradianceShA = low;

    auto high = Array<float, 16> {};
    for (int i = 0; i < 4; ++i)
        setColumn(high.data(), i, scaledCoefficient(sh, 4 + i, intensity), 0.f);
    high[3] = specularScaleOf(environment);
    shader.irradianceShB = high;

    shader.specularEnvironment = specularCubeFor(model, environment);
    shader.brdfLut = environment.hasSpecular() ? *environment.brdfLut
                                               : *model.fallbackWhiteTexture;
    bindLocalLighting(shader, environment.local);
}

GPU::Buffer makeLightBuffer(GPU::Device& device, const Vector<PunctualLight>& lights)
{
    auto recordCount = std::max(static_cast<int>(lights.size()), 1);
    auto records = GPU::StructBufferData<LightRecord> {recordCount};

    for (int i = 0; i < lights.size(); ++i)
    {
        const auto& light = lights[i];
        auto cone = spotConeFactors(light);
        records.set<&LightRecord::position>(i, hostVec3(light.position));
        records.set<&LightRecord::range>(i, light.range);
        records.set<&LightRecord::direction>(i, hostVec3(light.direction));
        records.set<&LightRecord::kind>(i, lightRecordKind(light.type));
        records.set<&LightRecord::colour>(i, hostVec3(light.colour));
        records.set<&LightRecord::intensity>(i, light.intensity);
        records.set<&LightRecord::spotScale>(i, cone.scale);
        records.set<&LightRecord::spotOffset>(i, cone.offset);
        records.set<&LightRecord::halfWidth>(i, hostVec3(light.halfWidth));
        records.set<&LightRecord::halfHeight>(i, hostVec3(light.halfHeight));
    }

    auto bytes = records.bytes();
    return device.makeBuffer(bytes.data(),
                             static_cast<std::int64_t>(bytes.size()),
                             GPU::BufferUsage::Storage);
}

void replaceLights(GpuModel& model, const Vector<PunctualLight>& lights)
{
    model.lights = lights;
    model.lightBuffer = makeLightBuffer(GPU::Device::shared(), lights);
}
} // namespace EACPModels::Render
