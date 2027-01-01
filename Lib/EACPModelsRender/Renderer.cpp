#include "Renderer.h"

#include "BindingPacking.h"
#include "DeviceQuality.h"
#include "GBufferBinding.h"
#include "Shaders/GBufferShader.h"
#include "Shaders/PbrShader.h"
#include "Shaders/ResolveExpandShader.h"
#include "Shaders/TonemapShader.h"
#include "Tracing/TracedScene.h"

#include <EACPModels/Lighting/LumaWeightedResolve.h>
#include <EACPModelsBlocks/Culling/ScreenFootprint.h>
#include <EACPModels/Maths/NormalMatrix.h>
#include <EACPModels/Scene/CameraPath.h>
#include <eacp/Core/Maths/Constants.h>
#include <eacp/Core/Utils/Logging.h>
#include <eacp/Core/Utils/Time.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace EACPModels::Render
{
namespace
{
// The longest time between frames the water's motion is followed over.
constexpr auto longestWaterStep = 0.1f;

bool drawsHashedHair(const GpuModel& model)
{
    return std::any_of(model.materials.begin(),
                       model.materials.end(),
                       [](const GpuMaterial& material)
                       { return isHashedHair(material.extensions.surface); });
}

// The light the water draws the sun as.
std::optional<int> firstDirectionalLight(const GpuModel& model)
{
    for (int i = 0; i < model.lights.size(); ++i)
        if (model.lights[i].type == LightType::Directional)
            return i;

    return {};
}

struct InstancePose
{
    Mat4 worldMatrix;
    Mat4 normalMatrix;
    bool mirrored = false;
};

struct DrawItem
{
    const DrawInstance* instance = nullptr;
    const GpuPrimitive* primitive = nullptr;
    const GpuMaterial* material = nullptr;
    InstancePose pose;
    bool skinned = false;
    float viewDistance = 0.f;

    // The instances one instanced draw puts at pose; null for a single draw.
    const InstanceBatch* batch = nullptr;

    // A single draw as the camera sees it.
    VisibleInstances single;

    // RenderOptions::wind, where the material sways.
    Blocks::WindValues wind;

    // Which copy of the scene a transmissive draw sees (see Renderer.h).
    int transmissionLayer = 0;
};

struct StreamedPalette
{
    GPU::BufferRange range;
    bool mirrored = false;
    bool written = false;
};

static_assert(sizeof(Mat4) == sizeof(float) * 16);

InstancePose restPoseOf(const DrawInstance& instance)
{
    return {instance.worldMatrix, instance.normalMatrix, instance.mirrored};
}

InstancePose poseAt(const Mat4& world)
{
    return {world, normalMatrixFor(world), isMirroring(world)};
}

InstancePose poseOf(const DrawInstance& instance,
                    const ModelDeformation& deformation)
{
    const auto* animated = deformation.nodeWorldMatrix(instance.nodeIndex);
    return animated == nullptr ? restPoseOf(instance) : poseAt(*animated);
}

bool isSkinnedDraw(const DrawInstance& instance, const GpuPrimitive& primitive)
{
    return primitive.skinned && instance.isSkinned();
}

Vector<Mat4> mergedPalette(const Vector<Mat4>& rest, Span<const Mat4> supplied)
{
    auto palette = rest;

    for (int i = 0; i < std::min(palette.size(), supplied.size()); ++i)
        palette[i] = supplied[i];

    if (palette.empty())
        palette.add(Mat4 {});

    return palette;
}

Span<const float> morphWeightsFor(const DrawInstance& instance,
                                  const ModelDeformation& deformation)
{
    auto animated = deformation.morphWeightsOf(instance.nodeIndex);
    return animated.empty() ? Span<const float> {instance.morphWeights} : animated;
}

// transmissive holds the opaque and masked draws with transmission when they
// are kept apart to see a copy of the rest; otherwise they are in opaque.
struct DrawLists
{
    Vector<DrawItem> opaque;
    Vector<DrawItem> transmissive;
    Vector<DrawItem> blended;

    // Single draws left out as out of view; instanced ones are culled as
    // they are drawn.
    int culled = 0;
};

void cullToCamera(InstanceCuller& culler,
                  const RenderOptions& options,
                  const Mat4& viewProjection,
                  const SceneCamera& camera,
                  int pixelHeight)
{
    if (options.frustumCulling)
        culler.setView(
            viewProjection,
            Blocks::FrustumPlanes::SidesNearAndFar,
            DetailView::from(camera, pixelHeight, options.detailPixelError));
}

bool isWaterMaterial(const GpuModel& model,
                     const GpuMaterial& material,
                     const RenderOptions& options)
{
    auto isMaterial = [&](int index)
    {
        return index >= 0 && index < static_cast<int>(model.materials.size())
               && &model.materials[index] == &material;
    };

    return options.water.enabled
           && std::any_of(options.waterMaterials.begin(),
                          options.waterMaterials.end(),
                          isMaterial);
}

bool isTransmissive(const GpuMaterial& material, bool forceUnlit)
{
    return !forceUnlit && !material.unlit && material.extensions.hasTransmission();
}

bool getsWet(const GpuMaterial& material, bool forceUnlit)
{
    return !forceUnlit && !material.unlit && !material.extensions.hasTransmission();
}

bool hasWeather(const RenderOptions& options)
{
    return options.wind.enabled || options.wetness.isOn()
           || options.waterSurface.enabled;
}

// Rain runs off leaves.
Blocks::Wetness wetnessFor(const GpuMaterial& material, const RenderOptions& options)
{
    constexpr auto shareOnLeaves = 0.5f;
    auto wetness = options.wetness;

    if (material.sways)
    {
        wetness.wetness *= shareOnLeaves;
        wetness.puddles = 0.f;
    }

    return wetness;
}

VisibleInstances
    visibleOf(const DrawItem& item, const GpuModel& model, InstanceCuller& culler)
{
    auto shape = CullingShape::of(
        model.meshes[item.instance->meshIndex], *item.primitive, item.skinned);
    shape.slack = Blocks::longestWindShift(item.wind);
    return culler.visibleOf(shape, item.pose.worldMatrix, item.batch);
}

// The instances of a collected draw; a single one was tested on its way into
// the lists.
VisibleInstances visibleInstances(const DrawItem& item,
                                  const GpuModel& model,
                                  InstanceCuller& culler)
{
    return item.batch != nullptr ? visibleOf(item, model, culler) : item.single;
}

bool drawsBehindTransmission(const GpuMaterial& material, bool forceUnlit)
{
    return material.alphaMode != AlphaMode::Blend
           && isTransmissive(material, forceUnlit);
}

Blocks::FogSettings fogFor(const RenderOptions& options, const GpuModel& model)
{
    auto fog = options.fog;

    if (!fog.sunFromLight)
        return fog;

    for (const auto& light: model.lights)
    {
        if (light.type == LightType::Directional)
        {
            fog.haze.towardSun = -light.direction;
            break;
        }
    }

    return fog;
}

// Clear glass a lens focuses through: thin-walled, or a slab thin enough (in
// the mesh's units) to barely move what is behind it, and smooth enough not
// to blur it.
constexpr auto thinGlassThickness = 0.02f;
constexpr auto clearGlassRoughness = 0.25f;

bool isThinClearGlass(const GpuMaterial& material, bool forceUnlit)
{
    const auto& extensions = material.extensions;
    auto thin =
        !extensions.hasVolume() || extensions.thicknessFactor <= thinGlassThickness;
    return drawsBehindTransmission(material, forceUnlit) && thin
           && material.roughnessFactor <= clearGlassRoughness;
}

bool isDrawable(const GpuPrimitive& primitive)
{
    return primitive.vertexBuffer.has_value() && primitive.vertexBuffer->isValid()
           && primitive.vertexCount > 0;
}

const GpuMaterial& materialFor(const GpuModel& model,
                               const GpuPrimitive& primitive,
                               const GpuMaterial& fallback)
{
    if (primitive.materialIndex >= 0
        && primitive.materialIndex < model.materials.size())
        return model.materials[primitive.materialIndex];

    return fallback;
}

// Where the palette's joints, on average, carry a point bound to the mesh:
// the point itself in the rest pose, and a skinned primitive's rough
// whereabouts once the skeleton moves, which is enough to sort it.
Vec3 skinnedCentre(const Vec3& localCentre, Span<const Mat4> palette)
{
    if (palette.empty())
        return localCentre;

    auto sum = Vec3 {};

    for (const auto& joint: palette)
        sum = sum + transformPoint(joint, localCentre);

    return sum * (1.f / static_cast<float>(palette.size()));
}

float viewDistanceOf(const Mat4& worldMatrix,
                     const GpuMesh& mesh,
                     const GpuPrimitive& primitive,
                     Span<const Mat4> skinPalette,
                     const Mat4& viewMatrix)
{
    auto localCentre =
        primitive.bounds.empty() ? mesh.bounds.centre() : primitive.bounds.centre();
    auto meshCentre = skinnedCentre(localCentre, skinPalette);
    auto worldCentre = transformPoint(worldMatrix, meshCentre);
    return -transformPoint(viewMatrix, worldCentre).z;
}

// Blended primitives are sorted back to front one instance at a time, which
// one instanced draw cannot do, so an instanced node's blended primitives are
// drawn once per instance, each at its own world matrix.
template <typename AddDraw>
void addPerInstanceDraws(const DrawInstance& instance,
                         const InstancePose& nodePose,
                         AddDraw&& add)
{
    for (const auto& batch: instance.instanceBatches)
        for (const auto& local: batch.matrices)
            add(poseAt(nodePose.worldMatrix * local), nullptr);
}

template <typename Visit>
void forEachDrawable(const GpuModel& model,
                     const GpuMaterial& fallbackMaterial,
                     Visit&& visit)
{
    for (const auto& instance: model.instances)
    {
        if (instance.meshIndex < 0 || instance.meshIndex >= model.meshes.size())
            continue;

        for (const auto& primitive: model.meshes[instance.meshIndex].primitives)
            if (isDrawable(primitive))
                visit(materialFor(model, primitive, fallbackMaterial));
    }
}

bool hasTransmissiveDraws(const GpuModel& model, bool forceUnlit)
{
    if (forceUnlit || !model.isValid())
        return false;

    const auto fallbackMaterial = GpuMaterial {};
    auto found = false;
    forEachDrawable(model,
                    fallbackMaterial,
                    [&](const GpuMaterial& material)
                    { found = found || isTransmissive(material, forceUnlit); });
    return found;
}

enum class WantedDraws
{
    // With the transmissive draws among the opaque ones.
    together,
    transmissiveApart,
    transmissiveAndBlended
};

template <typename WindOf>
DrawLists collectDrawLists(const GpuModel& model,
                           const Mat4& viewMatrix,
                           const GpuMaterial& fallbackMaterial,
                           const ModelDeformation& deformation,
                           WantedDraws wanted,
                           bool forceUnlit,
                           InstanceCuller& culler,
                           WindOf&& windOf)
{
    auto lists = DrawLists {};

    if (!model.isValid())
        return lists;

    for (const auto& instance: model.instances)
    {
        if (instance.meshIndex < 0 || instance.meshIndex >= model.meshes.size())
            continue;

        const auto& mesh = model.meshes[instance.meshIndex];
        auto instancePose = poseOf(instance, deformation);

        for (const auto& primitive: mesh.primitives)
        {
            if (!isDrawable(primitive))
                continue;

            const auto& material = materialFor(model, primitive, fallbackMaterial);
            auto blended = material.alphaMode == AlphaMode::Blend;
            auto transmissive = wanted != WantedDraws::together
                                && drawsBehindTransmission(material, forceUnlit);

            if (wanted == WantedDraws::transmissiveAndBlended && !blended
                && !transmissive)
                continue;

            auto skinned = isSkinnedDraw(instance, primitive);
            auto palette = skinned ? deformation.skinPalette(instance.nodeIndex)
                                   : Span<const Mat4> {};
            auto& list = blended        ? lists.blended
                         : transmissive ? lists.transmissive
                                        : lists.opaque;
            auto wind = windOf(material);

            auto add = [&](const InstancePose& pose, const InstanceBatch* batch)
            {
                auto item = DrawItem {};
                item.instance = &instance;
                item.primitive = &primitive;
                item.material = &material;
                item.pose = pose;
                item.skinned = skinned;
                item.batch = batch;
                item.wind = wind;

                if (batch == nullptr)
                    item.single = visibleOf(item, model, culler);

                if (!item.single.any())
                {
                    ++lists.culled;
                    return;
                }

                item.viewDistance = viewDistanceOf(
                    pose.worldMatrix, mesh, primitive, palette, viewMatrix);
                list.add(item);
            };

            if (!instance.isInstanced())
                add(instancePose, nullptr);
            else if (blended)
                addPerInstanceDraws(instance, instancePose, add);
            else
                for (const auto& batch: instance.instanceBatches)
                    add(instancePose, &batch);
        }
    }

    auto frontToBack = [](const DrawItem& a, const DrawItem& b)
    { return a.viewDistance < b.viewDistance; };
    std::stable_sort(lists.opaque.begin(), lists.opaque.end(), frontToBack);

    auto backToFront = [](const DrawItem& a, const DrawItem& b)
    { return a.viewDistance > b.viewDistance; };
    std::stable_sort(
        lists.transmissive.begin(), lists.transmissive.end(), backToFront);
    std::stable_sort(lists.blended.begin(), lists.blended.end(), backToFront);

    return lists;
}

// Skinned, morphed and instanced draws reach past their primitive's bounds,
// so they are taken to cover the screen.
Blocks::ScreenRect screenRectOf(const DrawItem& item, const Mat4& viewProjection)
{
    const auto& primitive = *item.primitive;

    if (item.skinned || item.batch != nullptr || primitive.hasMorphTargets()
        || primitive.bounds.empty())
        return Blocks::ScreenRect::wholeScreen();

    return Blocks::screenRectOf(primitive.bounds,
                                viewProjection * item.pose.worldMatrix);
}

int assignTransmissionLayers(Vector<DrawItem>& backToFront,
                             const Mat4& viewProjection)
{
    auto rects = Vector<Blocks::ScreenRect> {};

    for (const auto& item: backToFront)
        rects.add(screenRectOf(item, viewProjection));

    auto layers = Blocks::overlapLayers(rects, maxTransmissionLayers);

    for (int index = 0; index < static_cast<int>(layers.size()); ++index)
        backToFront[index].transmissionLayer = layers[index];

    return std::max(Blocks::layerCountOf(layers), 1);
}

Vector<DrawItem> drawsInLayer(const Vector<DrawItem>& items, int layer)
{
    auto inLayer = Vector<DrawItem> {};

    for (const auto& item: items)
        if (item.transmissionLayer == layer)
            inLayer.add(item);

    return inLayer;
}

struct GlassLayer
{
    bool drawsGlass = false;
    int culledDraws = 0;
    int culledInstances = 0;
};

// What is in view to draw once the solid scene is: the transmissive draws a
// layer at a time, then the blended ones in the last layer's pass.
struct DrawsAfterCopy
{
    bool readsCopy() const
    {
        return blendedReadsCopy
               || std::any_of(layers.begin(),
                              layers.end(),
                              [](const GlassLayer& layer)
                              { return layer.drawsGlass; });
    }

    Vector<GlassLayer> layers;
    bool drawsBlended = false;
    bool blendedReadsCopy = false;
};

DrawsAfterCopy findDrawsAfterCopy(DrawLists& lists,
                                  const GpuModel& model,
                                  const Mat4& viewProjection,
                                  bool forceUnlit,
                                  InstanceCuller& culler)
{
    auto found = DrawsAfterCopy {};
    found.layers.resize(
        assignTransmissionLayers(lists.transmissive, viewProjection));

    for (const auto& item: lists.transmissive)
    {
        auto& layer = found.layers[item.transmissionLayer];
        auto visible = visibleInstances(item, model, culler);

        if (visible.any())
            layer.drawsGlass = true;
        else
            ++layer.culledDraws;

        layer.culledInstances += visible.culled;
    }

    found.drawsBlended = !lists.blended.empty();
    found.blendedReadsCopy =
        std::any_of(lists.blended.begin(),
                    lists.blended.end(),
                    [&](const DrawItem& item)
                    { return isTransmissive(*item.material, forceUnlit); });
    return found;
}

// A camera that sees all of the scene in the first of evenSlices slices of its
// depth.
SceneCamera cameraOutside(const Bounds& bounds, int evenSlices)
{
    constexpr auto fieldOfView = eacp::Maths::pi / 3.f;
    auto radius = std::max(length(bounds.size()) * 0.5f, 1e-3f);
    auto centre = bounds.centre();
    auto sceneDepth = radius * 2.f;
    return cameraLookingAt(centre + Vec3 {0.f, 0.f, radius * 2.f},
                           centre,
                           fieldOfView,
                           radius,
                           radius + sceneDepth * static_cast<float>(evenSlices));
}

int pixelExtent(float size)
{
    return std::max(0, static_cast<int>(std::lround(size)));
}

int supportedSampleCount(int requested)
{
    if (requested <= 1)
        return 1;

    if (GPU::Device::shared().supportsSampleCount(requested))
        return requested;

    return 1;
}

GPU::Texture
    makeHdrTarget(int width, int height, int sampleCount, const Vec4& clearColor)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = width;
    desc.height = height;
    desc.format = Renderer::hdrFormat;
    desc.renderTarget = true;
    desc.depth = true;
    desc.sampleCount = sampleCount;
    desc.clearColor = {clearColor.x, clearColor.y, clearColor.z, clearColor.w};
    return GPU::Device::shared().makeTexture(desc, nullptr);
}

// The model's lights as particles see them. They scatter what falls on them
// all round, so a light counts as it does on a white wall: over pi.
Blocks::ParticleSystemView particleLightingOf(const GpuModel& model)
{
    constexpr auto perPi = 0.31830989f;
    constexpr auto unlimited = 1.0e4f;
    auto view = Blocks::ParticleSystemView {};

    if (auto sun = firstDirectionalLight(model); sun.has_value())
    {
        const auto& light = model.lights[*sun];
        view.sunTravel = light.direction;
        view.sunRadiance = light.colour * (light.intensity * perPi);
    }

    for (const auto& light: model.lights)
        if (light.type == LightType::Point
            && view.lights.size() < Blocks::maxParticleSystemLights)
            view.lights.add({light.position,
                             light.colour * (light.intensity * perPi),
                             light.range > 0.f ? light.range : unlimited});

    return view;
}

// Where a shelter's heights start in the shading tables' buffer.
int shelterRecord()
{
    return shadingTableRecords().size() / 4;
}

GPU::Texture makeExpandedTarget(int width, int height)
{
    auto desc = GPU::TextureDescriptor {};
    desc.width = width;
    desc.height = height;
    desc.format = Renderer::hdrFormat;
    desc.renderTarget = true;
    return GPU::Device::shared().makeTexture(desc, nullptr);
}

PbrShadingRate shadingRateFor(const RenderOptions& options, int sampleCount)
{
    auto perSample = options.sampleShading && sampleCount > 1
                     && GPU::Device::shared().supportsSampleRateShading();
    return perSample ? PbrShadingRate::PerSample : PbrShadingRate::PerPixel;
}

// The upscaler antialiases by itself, from single-sampled jittered frames, and
// takes MSAA's place as it takes temporal antialiasing's.
int sceneSampleCountFor(const RenderOptions& options)
{
    return options.upscales() ? 1 : supportedSampleCount(options.sampleCount);
}

bool drawsGBufferFor(const RenderOptions& options)
{
    return options.gBuffer || options.temporalAntialiasing.enabled
           || options.upscales() || options.anyRayTracing()
           || options.screenOcclusion.enabled || options.lightShafts.enabled
           || options.depthOfField.enabled || options.motionBlur.enabled
           || options.waterSurface.enabled || options.drawsOverScene();
}

Span<const Blocks::ParticleField> particleFieldsOf(const RenderOptions& options)
{
    return {options.particles.data(), options.particles.size()};
}

bool drawsParticlesInScenePass(const RenderOptions& options)
{
    return !drawsGBufferFor(options)
           && Blocks::drawsAnyParticles(particleFieldsOf(options));
}

void drawSurfaceMarks(GPU::RenderPass& pass,
                      const Mat4& viewProjection,
                      const Vec3& eye,
                      GPU::PixelFormat colourFormat,
                      int sampleCount,
                      const RenderOptions& options)
{
    if (options.surfaceMarks == nullptr)
        return;

    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = colourFormat;
    pipeline.sampleCount = sampleCount;
    pipeline.depth = true;

    if (options.surfaceMarks->prepare(pipeline))
        options.surfaceMarks->draw(pass, viewProjection, eye);
}

bool drawsReducedHair(const RenderOptions& options)
{
    static const auto deviceAsksForIt =
        qualityForThisDevice() == DeviceQuality::Reduced;
    return options.reducedHair.value_or(deviceAsksForIt);
}

bool cutsHairPlainly(const RenderOptions& options)
{
    static const auto deviceAsksForIt =
        qualityForThisDevice() == DeviceQuality::Reduced;
    return options.plainHairUnderFallbackUpscaler.value_or(deviceAsksForIt)
           && GPU::Device::shared().usesUpscalerFallback();
}

bool spreadsSkinLight(const RenderOptions& options)
{
    static const auto deviceAffordsIt =
        qualityForThisDevice() == DeviceQuality::Full;
    return !options.unlit && options.skinDiffusion.value_or(deviceAffordsIt);
}

bool isSpreadSkin(const GpuMaterial& material)
{
    const auto& extensions = material.extensions;
    return extensions.surface.model == SurfaceModel::Skin && !material.unlit
           && material.alphaMode != AlphaMode::Blend
           && !extensions.hasTransmission();
}

const GpuMaterial* firstSpreadSkin(const GpuModel& model)
{
    auto found = std::ranges::find_if(model.materials, isSpreadSkin);
    return found != model.materials.end() ? &*found : nullptr;
}

float resolveWeightFor(const RenderOptions& options, int sampleCount)
{
    if (!options.lumaWeightedResolve || sampleCount <= 1 || options.bloom.enabled
        || drawsParticlesInScenePass(options))
        return 0.f;

    return std::max(options.exposure, 0.f);
}

Graphics::Color storedClearColour(const Graphics::Color& clear, float weight)
{
    auto stored = compressForResolve({clear.r, clear.g, clear.b}, weight);
    return {stored.x, stored.y, stored.z, clear.a};
}

// What a frame that draws meanwhile spends on making pipelines for later ones.
constexpr auto pipelineMillisecondsPerFrame = 6.0;

bool awaitsPipelines()
{
    return GPU::AsyncPipelines::stats(GPU::Device::shared()).pending() > 0;
}
} // namespace

Graphics::Color displayedBackground(const RenderOptions& options)
{
    return toDisplay(options.clearColor, options.exposure, options.tonemapper);
}

Renderer::Renderer() = default;
Renderer::~Renderer() = default;
Renderer::Renderer(Renderer&&) noexcept = default;
Renderer& Renderer::operator=(Renderer&&) noexcept = default;

void Renderer::setEnvironment(EnvironmentLighting environmentToUse)
{
    environmentLighting.emplace(std::move(environmentToUse));
}

EnvironmentLighting& Renderer::environment()
{
    if (!environmentLighting.has_value())
        environmentLighting.emplace(EnvironmentLighting::neutral());

    return *environmentLighting;
}

bool Renderer::hasEnvironment() const
{
    return environmentLighting.has_value();
}

void Renderer::setAtmosphereSettings(const AtmosphereLightingSettings& settings)
{
    atmosphereSettings = settings;
}

void Renderer::setAtmosphere(const Blocks::Atmosphere& atmosphere)
{
    if (!atmosphereLight.has_value())
        atmosphereLight.emplace(atmosphereSettings);

    atmosphereLight->update(atmosphere);
}

void Renderer::setAtmosphereNow(const Blocks::Atmosphere& atmosphere)
{
    if (!atmosphereLight.has_value())
        atmosphereLight.emplace(atmosphereSettings);

    atmosphereLight->updateNow(atmosphere);
}

void Renderer::clearAtmosphere()
{
    atmosphereLight.reset();
}

const AtmosphereLighting* Renderer::atmosphereLighting() const
{
    return atmosphereLight.has_value() ? &*atmosphereLight : nullptr;
}

void Renderer::setReflectionProbe(const ReflectionProbeSettings& settings)
{
    if (!probe.has_value() || probe->getSettings() != settings)
        probe.emplace(settings);
}

void Renderer::clearReflectionProbe()
{
    probe.reset();
}

void Renderer::recaptureReflectionProbe()
{
    if (probe.has_value())
        probe->requestCapture();
}

const ReflectionProbe* Renderer::reflectionProbe() const
{
    return probe.has_value() && probe->isReady() ? &*probe : nullptr;
}

void Renderer::setWaitsForRayTracing(bool waits)
{
    tracingSwitch.setWaits(waits);
}

bool Renderer::drawsRayTracing(const RenderOptions& options) const
{
    return tracingSwitch.isWaiting(options) ? tracingSwitch.getShown().isOn()
                                            : options.anyRayTracing();
}

const GPU::Texture* Renderer::hdrTarget() const
{
    return hdrTexture.has_value() ? &*hdrTexture : nullptr;
}

int Renderer::hdrSampleCount() const
{
    return hdrTexture.has_value() ? hdrTexture->sampleCount() : 0;
}

const ShadowFrame& Renderer::shadowFrame() const
{
    return shadowMaps.lastFrame();
}

const SceneDraws& Renderer::lastSceneDraws() const
{
    return sceneDraws;
}

void Renderer::prepareTracing(GPU::Frame& frame,
                              const GpuModel& model,
                              const SceneCamera& camera,
                              const RenderOptions& asked,
                              const ModelDeformation& deformation,
                              int width,
                              int height,
                              bool hasGBuffer)
{
    if (tracingSwitch.isTracingReady() || awaitsPipelines())
        return;

    auto scope = GPU::AsyncPipelines::Scope {GPU::Device::shared()};

    if (!hasGBuffer)
    {
        drawGBuffer(frame,
                    model,
                    camera,
                    asked,
                    deformation,
                    width,
                    height,
                    asked.upscales());
        solidMotion = nullptr;
        focusSeesPastGlass = false;
        particlesSeePastGlass = false;
    }

    if (tracedSceneIncomplete)
        tracedModel = nullptr;

    traceLighting(frame,
                  model,
                  camera,
                  asked,
                  deformation,
                  static_cast<float>(width) / static_cast<float>(height));
    tracedThisFrame = false;
    overlayTracedThisFrame = false;
    tracedSceneIncomplete = awaitsPipelines();

    if (!tracedSceneIncomplete)
        tracingSwitch.setTracingReady();
}

bool Renderer::awaitsProbe(const GpuModel& model, const RenderOptions& asked) const
{
    return asked.reflectionProbe && probe.has_value() && !probe->isReady()
           && probe->needsCapture(model.uploadId);
}

bool Renderer::preparePipelinesFor(const GpuModel& model, const RenderOptions& asked)
{
    auto scope = GPU::AsyncPipelines::Scope {GPU::Device::shared()};
    auto spent = eacp::Time::Stopwatch {};
    auto traces = asked.anyRayTracing();
    auto localLighting =
        awaitsProbe(model, asked) || pbrEnvironment(asked).local.hasSpecular();
    auto sampleCount = sceneSampleCountFor(asked);
    auto shadingRate = shadingRateFor(asked, sampleCount);

    for (int i = 0; i < pipelines.size(); ++i)
    {
        auto key = pipelines[i].key;

        if (key.features.unlit)
            continue;

        key.features.tracedLighting = traces;
        key.features.screenOcclusion = !traces && asked.screenOcclusion.enabled;
        key.features.localLighting = localLighting;

        if (key.output == PbrOutput::Colour)
        {
            key.sampleCount = sampleCount;
            key.shadingRate = shadingRate;
        }

        if (hasPipeline(key))
            continue;

        if (spent.elapsedMilliseconds() > pipelineMillisecondsPerFrame)
            return false;

        shaderFor(key);
    }

    return true;
}

bool Renderer::leavesForLater(const PipelineKey& key)
{
    if (!pipelineTime.has_value() || hasPipeline(key)
        || pipelineTime->elapsedMilliseconds() <= pipelineMillisecondsPerFrame)
        return false;

    leftDrawsForLater = true;
    return true;
}

bool Renderer::hasPipeline(const PipelineKey& key) const
{
    return std::ranges::any_of(
        pipelines, [&](const PipelineEntry& entry) { return entry.key == key; });
}

namespace
{
std::string describeOverrides(const GPU::OverrideValues& overrides)
{
    auto described = std::string {};

    for (const auto& entry: overrides.entries())
    {
        if (entry.value.bits == 0)
            continue;

        described += described.empty() ? "" : " ";
        described += entry.name;

        if (entry.value.type != GPU::PipelineConstantType::Bool)
            described += "=" + std::to_string(entry.value.asInt());
    }

    return described.empty() ? "defaults" : described;
}

std::string pbrShaderName(PbrOutput output, PbrShadingRate shadingRate)
{
    if (output == PbrOutput::SkinLayers)
        return "PbrShader (skin layers)";

    return shadingRate == PbrShadingRate::PerSample ? "PbrShader (per sample)"
                                                    : "PbrShader";
}

// A draw without a pipeline is left out of the picture and nothing else says so.
// An asynchronous one is invalid until it is ready.
template <typename Program>
void prepareOrReport(const std::string& name,
                     Program& program,
                     const GPU::RenderPipelineDescriptor& descriptor,
                     const GPU::OverrideValues& overrides)
{
    program.prepare(descriptor, overrides);

    if (!program.pipeline().isValid() && !GPU::AsyncPipelines::isSupported())
        eacp::LOG(name,
                  ": the device made no pipeline, so its draws are missing (",
                  describeOverrides(overrides),
                  ")");
}
} // namespace

PbrShader& Renderer::shaderFor(const PipelineKey& key)
{
    for (auto& entry: pipelines)
    {
        if (entry.key == key)
            return *entry.shader;
    }

    auto shader = makeOwned<PbrShader>(key.shadingRate, key.output);
    auto desc = GPU::RenderPipelineDescriptor {};
    desc.colorFormat = key.colorFormat;
    desc.sampleCount = key.sampleCount;
    desc.topology = key.topology;
    desc.cullMode = key.cullMode;
    desc.frontFace = key.frontFace;
    desc.blendMode = key.blendMode;
    desc.depth = true;
    desc.depthCompare = GPU::DepthCompare::LessEqual;
    desc.depthWrite = key.depthWrite;

    if (key.output == PbrOutput::SkinLayers)
        SkinLayers::addTargetsTo(desc);

    prepareOrReport(pbrShaderName(key.output, key.shadingRate),
                    *shader,
                    desc,
                    key.features.overrides(key.output));

    auto* pointer = shader.get();
    pipelines.add(PipelineEntry {key, std::move(shader)});
    return *pointer;
}

GBufferShader& Renderer::gBufferShaderFor(const GBufferKey& key)
{
    for (auto& entry: gBufferPipelines)
    {
        if (entry.key == key)
            return *entry.shader;
    }

    auto shader = makeOwned<GBufferShader>();
    auto desc = Blocks::GBufferTargets::makePipeline();
    desc.topology = key.topology;
    desc.cullMode = key.cullMode;
    desc.frontFace = key.frontFace;
    prepareOrReport("GBufferShader", *shader, desc, key.features.overrides());

    auto* pointer = shader.get();
    gBufferPipelines.add(GBufferEntry {key, std::move(shader)});
    return *pointer;
}

TonemapShader& Renderer::tonemapShaderFor(const TonemapKey& key)
{
    auto& entry = tonemapShaders[key.withBloom ? 1 : 0];

    if (entry.shader && entry.key == key)
        return *entry.shader;

    entry.shader = makeOwned<TonemapShader>(
        key.withBloom ? TonemapInput::SceneWithBloom : TonemapInput::Scene);
    entry.key = key;

    auto desc = GPU::RenderPipelineDescriptor {};
    desc.colorFormat = key.colorFormat;
    desc.sampleCount = key.sampleCount;
    desc.depth = false;
    entry.shader->prepare(desc, makeTonemapOverrides(key.tonemapper));

    return *entry.shader;
}

const GPU::Texture& Renderer::hdrTargetFor(const HdrTargetKey& key)
{
    if (hdrTexture.has_value() && hdrKey == key)
        return *hdrTexture;

    hdrKey = key;
    hdrTexture.reset();
    hdrTexture =
        makeHdrTarget(key.width, key.height, key.sampleCount, key.clearColor);

    if (!hdrTexture->isValid() && key.sampleCount > 1)
        hdrTexture = makeHdrTarget(key.width, key.height, 1, key.clearColor);

    return *hdrTexture;
}

const GPU::Texture& Renderer::expandedScene(GPU::Frame& frame,
                                            const GPU::Texture& target)
{
    if (resolveWeight <= 0.f)
        return target;

    if (!expandedTexture.has_value() || expandedTexture->width() != target.width()
        || expandedTexture->height() != target.height())
    {
        expandedTexture.reset();
        expandedTexture = makeExpandedTarget(target.width(), target.height());
    }

    if (!expandedTexture->isValid())
        return target;

    auto& shader = preparedExpandShader();
    shader.resolvedImage = target;
    shader.resolveWeight = resolveWeight;

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Scene expand";
    auto pass = frame.beginPass(*expandedTexture, descriptor);
    pass.draw(shader);
    return *expandedTexture;
}

ResolveExpandShader& Renderer::preparedExpandShader()
{
    if (!expandShader)
    {
        expandShader = makeOwned<ResolveExpandShader>();
        auto desc = GPU::RenderPipelineDescriptor {};
        desc.colorFormat = GPU::pixelFormatFor(hdrFormat);
        desc.depth = false;
        expandShader->prepare(desc);
    }

    return *expandShader;
}

const GPU::Texture& Renderer::effectsOver(GPU::Frame& frame,
                                          const GPU::Texture& scene,
                                          const GpuModel& model,
                                          const SceneCamera& camera,
                                          const RenderOptions& options,
                                          float aspect)
{
    const auto* motion = gBufferTargets.getMotion();
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::pixelFormatFor(hdrFormat);
    pipeline.depth = false;

    if (motion == nullptr)
        return scene;

    auto drawsParticles = options.particleSystem != nullptr
                          && options.particleSystem->prepare(pipeline);
    auto effects = Vector<Blocks::SceneEffect*> {};

    for (auto* effect: options.effects)
        if (effect != nullptr && effect->prepare(pipeline))
            effects.add(effect);

    if (!drawsParticles && effects.empty())
        return scene;

    if (!particleTexture.has_value() || particleTexture->width() != scene.width()
        || particleTexture->height() != scene.height())
    {
        particleTexture.reset();
        particleTexture = makeExpandedTarget(scene.width(), scene.height());
    }

    if (!particleTexture->isValid())
        return scene;

    auto view = particleLightingOf(model);
    auto sun = waterSunOf(model);
    view.sunShadow = sun.has_value() ? sun->shadow : nullptr;
    view.viewProjection = camera.viewProjection(aspect);
    view.camera =
        Blocks::TraceCamera::fromView(camera.view, camera.verticalFov, aspect);
    auto environment = pbrEnvironment(options);
    auto fromAbove = environment.irradiance.evaluate({0.f, 1.f, 0.f});
    auto fromBelow = environment.irradiance.evaluate({0.f, -1.f, 0.f});
    view.ambient = (fromAbove + fromBelow) * (environment.intensity * 0.5f);
    view.sceneDepth = Blocks::ParticleSceneDepth::fromMotion(*motion);

    auto& copy = preparedExpandShader();
    copy.resolvedImage = scene;
    copy.resolveWeight = 0.f;

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Particles";
    auto pass = frame.beginPass(*particleTexture, descriptor);
    pass.draw(copy);

    auto seconds = options.effectSeconds.value_or(options.timeSeconds);

    for (auto* effect: effects)
        effect->draw(pass, {view, &scene, seconds});

    if (drawsParticles)
        options.particleSystem->draw(pass, view);

    return *particleTexture;
}

void Renderer::prepareShelter(const RenderOptions& options)
{
    const auto* shelter = options.wetness.isOn() ? options.wetness.shelter : nullptr;

    if (shelter == nullptr || shelter->getRevision() == shelterRevision)
        return;

    auto records = shadingTableRecords();
    const auto& heights = shelter->getHeights();
    auto start = records.size();
    records.resize(start + (heights.size() + 3) / 4 * 4,
                   Blocks::ShelterMap::openSky);
    std::copy(heights.begin(), heights.end(), records.begin() + start);

    shelteredTables.reset();
    shelteredTables =
        GPU::Device::shared().makeBuffer(records, GPU::BufferUsage::Storage);
    waterCaustics.setLeadingRecords(records);
    shelterRevision = shelter->getRevision();
}

const GPU::Buffer& Renderer::shadingTablesFor(const GpuModel& model) const
{
    return shelteredTables.has_value() ? *shelteredTables : *model.shadingTables;
}

PbrEnvironment Renderer::pbrEnvironment(const RenderOptions& options) const
{
    auto result = atmosphereLight.has_value()
                      ? PbrEnvironment::from(*atmosphereLight)
                  : environmentLighting.has_value()
                      ? PbrEnvironment::from(*environmentLighting)
                      : PbrEnvironment::neutral();
    result.intensity = options.environmentIntensity;

    if (options.reflectionProbe)
        result.local = LocalLighting::from(reflectionProbe());

    return result;
}

GPU::BufferRange Renderer::streamPalette(Span<const Mat4> palette)
{
    if (!jointPalettes)
        jointPalettes = makeOwned<GPU::StreamingBuffers>(GPU::BufferUsage::Storage);

    auto bytes = static_cast<std::int64_t>(palette.size()) * sizeof(Mat4);
    return jointPalettes->write(palette.data(), bytes);
}

Vector<ShadowCaster> Renderer::shadowCasters(const GpuModel& model,
                                             const ModelDeformation& deformation)
{
    static const auto fallbackMaterial = GpuMaterial {};
    auto casters = Vector<ShadowCaster> {};
    casterPalettes.clear();

    if (!model.isValid())
        return casters;

    for (const auto& instance: model.instances)
    {
        if (instance.meshIndex < 0 || instance.meshIndex >= model.meshes.size())
            continue;

        const auto& mesh = model.meshes[instance.meshIndex];
        auto pose = poseOf(instance, deformation);
        auto palette = std::optional<GPU::BufferRange> {};
        auto joints = Span<const Mat4> {};

        for (const auto& primitive: mesh.primitives)
        {
            if (!isDrawable(primitive))
                continue;

            if (isSkinnedDraw(instance, primitive) && !palette.has_value())
            {
                casterPalettes.add(makeOwned<Vector<Mat4>>(
                    mergedPalette(instance.restPalette,
                                  deformation.skinPalette(instance.nodeIndex))));
                joints = Span<const Mat4> {*casterPalettes.back()};
                palette = streamPalette(joints);
            }

            auto caster = ShadowCaster {};
            caster.primitive = &primitive;
            caster.material = &materialFor(model, primitive, fallbackMaterial);
            caster.worldMatrix = pose.worldMatrix;
            caster.morphWeights = morphWeightsFor(instance, deformation);

            if (isSkinnedDraw(instance, primitive))
            {
                caster.jointPalette = palette;
                caster.joints = joints;
            }

            if (!instance.isInstanced())
                casters.add(caster);

            for (const auto& batch: instance.instanceBatches)
            {
                caster.instances = &batch;
                casters.add(caster);
            }
        }
    }

    return casters;
}

void Renderer::render(GPU::Frame& frame,
                      const GpuModel& model,
                      const OrbitCamera& camera,
                      const RenderOptions& options,
                      const ModelDeformation& deformation)
{
    render(frame, model, camera.sceneCamera(), options, deformation);
}

void Renderer::drawScene(GPU::RenderPass& pass,
                         const GpuModel& model,
                         const OrbitCamera& camera,
                         GPU::PixelFormat colorFormat,
                         int sampleCount,
                         const RenderOptions& options,
                         const ModelDeformation& deformation)
{
    drawScene(pass,
              model,
              camera.sceneCamera(),
              colorFormat,
              sampleCount,
              options,
              deformation);
}

void Renderer::render(GPU::Frame& frame,
                      const GpuModel& model,
                      const SceneCamera& camera,
                      const RenderOptions& options,
                      const ModelDeformation& deformation)
{
    if (!tracingSwitch.isWaiting(options))
    {
        if (tracingSwitch.show(options))
            traced.resetHistory();

        renderShown(frame, model, camera, options, options, deformation);
        return;
    }

    auto shown = options;
    tracingSwitch.getShown().applyTo(shown);
    renderShown(frame, model, camera, shown, options, deformation);

    auto prepared = preparePipelinesFor(model, options);
    auto tracingReady = !options.anyRayTracing() || tracingSwitch.isTracingReady();
    tracingSwitch.setReady(prepared && tracingReady && !awaitsProbe(model, options)
                           && !awaitsPipelines());
}

void Renderer::renderShown(GPU::Frame& frame,
                           const GpuModel& model,
                           const SceneCamera& camera,
                           const RenderOptions& options,
                           const RenderOptions& asked,
                           const ModelDeformation& deformation)
{
    auto size = frame.pixelSize();
    auto output = Blocks::UpscaleSize {pixelExtent(size.x), pixelExtent(size.y)};

    if (output.width <= 0 || output.height <= 0)
        return;

    auto upscales = options.upscales();
    auto input =
        upscales ? Blocks::getUpscaleInputSize(output, options.renderScale) : output;
    auto width = input.width;
    auto height = input.height;

    if (atmosphereLight.has_value())
        atmosphereLight->bake(frame);
    else
        environment().bake(frame);

    auto sampleCount = sceneSampleCountFor(options);
    auto weight = resolveWeightFor(options, sampleCount);
    auto clear = storedClearColour(options.clearColor, weight);
    const auto& target = hdrTargetFor(
        {width, height, sampleCount, Vec4 {clear.r, clear.g, clear.b, clear.a}});

    if (!target.isValid())
        return;

    resolveWeight = weight;

    if (previousFrame.model != &model)
    {
        resetTemporalHistory();
        previousFrame.model = &model;
    }

    auto antialiasing = options.temporalAntialiasing;
    antialiasing.enabled = antialiasing.enabled && !upscales;
    auto focusesOnHair = options.depthOfField.enabled && drawsHashedHair(model);
    if (focusesOnHair)
        antialiasing.keptDepth = Blocks::KeptDepth::Nearest;

    // The mean blurs away what the upscaler leaves of the hair's pattern.
    auto focusDepthResolve = Blocks::TemporalSettings {
        .enabled = upscales && focusesOnHair, .keptDepth = Blocks::KeptDepth::Mean};
    auto upscaling = options.upscaling;
    upscaling.enabled = upscales;
    upscaling.colourFormat = hdrFormat;

    auto jitter = temporal.beginFrame(width, height, antialiasing);
    auto upscaleJitter = upscaler.beginFrame(input, output, upscaling);
    focusDepth.beginFrame(width, height, focusDepthResolve);

    if (upscales)
        jitter = upscaleJitter;

    hairAlphaFrame.reset();

    auto resolvesHair =
        !temporalResolveFailed && !(upscales && cutsHairPlainly(options));

    if (upscales && resolvesHair)
        hairAlphaFrame = upscaler.getFrameIndex();
    else if (antialiasing.enabled && resolvesHair)
        hairAlphaFrame = temporal.getFrameIndex();

    projectionJitter = Blocks::getJitterInClipSpace(jitter, width, height);

    auto casters = options.shadows.enabled ? shadowCasters(model, deformation)
                                           : Vector<ShadowCaster> {};

    for (auto& caster: casters)
        caster.wind = windFor(*caster.material, options);

    culler.beginFrame();

    shadowMaps.render(frame,
                      model,
                      Span<const ShadowCaster>(casters.data(), casters.size()),
                      camera,
                      static_cast<float>(width) / static_cast<float>(height),
                      options.shadows);
    prepareShelter(options);
    renderCaustics(frame, model, options);

    auto aspect = static_cast<float>(width) / static_cast<float>(height);

    if (probe.has_value())
    {
        auto needsCapture = probe->needsCapture(model.uploadId);
        auto capturesAhead =
            needsCapture && asked.reflectionProbe && !options.reflectionProbe;

        if (!capturesAhead)
            probe->releaseCaptureTargets();

        if (capturesAhead || (needsCapture && options.reflectionProbe))
            captureReflectionProbe(
                frame,
                model,
                camera,
                aspect,
                Span<const ShadowCaster>(casters.data(), casters.size()),
                capturesAhead ? asked : options,
                deformation,
                capturesAhead ? ProbeCapture::inSteps : ProbeCapture::atOnce);
    }

    auto drawsGBuffer = drawsGBufferFor(options);
    auto particlesInScenePass = drawsParticlesInScenePass(options);
    auto particleView = Blocks::ParticleView::from(
        camera.view, camera.projection(aspect), options.timeSeconds);

    waterDrawnThisFrame = false;
    focusSeesPastGlass = false;
    particlesSeePastGlass = false;
    tracesBehindGlass = false;
    overlayTracedThisFrame = false;
    solidMotion = nullptr;

    auto startsTracing = asked.anyRayTracing() && !options.anyRayTracing();

    if (drawsGBuffer)
    {
        drawGBuffer(frame,
                    model,
                    camera,
                    startsTracing ? asked : options,
                    deformation,
                    width,
                    height,
                    upscales);
    }
    else
    {
        gBufferTargets.release();
        previousFrame.valid = false;
    }

    tracedThisFrame = false;

    if (drawsGBuffer && options.anyRayTracing())
        traceLighting(frame, model, camera, options, deformation, aspect);

    if (!tracedThisFrame)
        occludeFromScreen(frame, camera, options, aspect);

    if (startsTracing)
    {
        prepareTracing(
            frame, model, camera, asked, deformation, width, height, drawsGBuffer);
        tracesBehindGlass = false;
    }

    skinDrawnApart =
        drawSkinLayers(frame, model, camera, options, deformation, target);

    auto drawPart = [&](const GPU::RenderPassDescriptor& descriptor,
                        ScenePart part,
                        const SceneColourPyramid* scene,
                        int transmissionLayer)
    {
        auto pass = frame.beginPass(target, descriptor);

        if (part != ScenePart::afterCopy && solidMotion != nullptr
            && target.sampleCount() == 1)
            depthPriming.draw(pass,
                              *solidMotion,
                              jitteredProjection(camera, aspect),
                              GPU::pixelFormatFor(hdrFormat));

        auto layers = drawScenePart(pass,
                                    model,
                                    camera,
                                    GPU::pixelFormatFor(hdrFormat),
                                    target.sampleCount(),
                                    options,
                                    deformation,
                                    part,
                                    scene,
                                    transmissionLayer);
        auto endsScene =
            part == ScenePart::everything
            || (part == ScenePart::afterCopy && transmissionLayer == layers - 1);

        if (endsScene && particlesInScenePass)
            particles.draw(pass,
                           {.colourFormat = GPU::pixelFormatFor(hdrFormat),
                            .sampleCount = target.sampleCount(),
                            .depth = true},
                           particleFieldsOf(options),
                           particleView,
                           particleLighting(model, options));
    };

    auto scenePass = GPU::RenderPassDescriptor {};
    scenePass.clearColor = clear;
    scenePass.label = "Scene";

    auto drawsAfterCopy = DrawsAfterCopy {};

    if (waterDrawnThisFrame || hasTransmissiveDraws(model, options.unlit))
    {
        const auto fallbackMaterial = GpuMaterial {};
        cullToCamera(culler,
                     options,
                     jitteredProjection(camera, aspect) * camera.view,
                     camera,
                     height);
        auto lists = collectDrawLists(model,
                                      camera.view,
                                      fallbackMaterial,
                                      deformation,
                                      WantedDraws::transmissiveAndBlended,
                                      options.unlit,
                                      culler,
                                      [&](const GpuMaterial& material)
                                      { return windFor(material, options); });
        drawsAfterCopy = findDrawsAfterCopy(lists,
                                            model,
                                            camera.projection(aspect) * camera.view,
                                            options.unlit,
                                            culler);
    }

    if (!drawsAfterCopy.readsCopy() && !waterDrawnThisFrame)
    {
        drawPart(scenePass, ScenePart::everything, nullptr, 0);
    }
    else
    {
        scenePass.depthAction = GPU::DepthAction::Keep;
        drawPart(scenePass, ScenePart::beforeCopy, nullptr, 0);

        if (waterDrawnThisFrame)
            drawWater(frame, target, model, camera, options);

        auto behindPass = GPU::RenderPassDescriptor {};
        behindPass.clear = false;
        behindPass.depthAction = GPU::DepthAction::Resume;
        behindPass.label = "Scene behind glass";

        for (int index = 0; index < drawsAfterCopy.layers.size(); ++index)
        {
            const auto& layer = drawsAfterCopy.layers[index];
            auto isLast = index == drawsAfterCopy.layers.size() - 1;
            auto endsScene =
                isLast && (drawsAfterCopy.drawsBlended || particlesInScenePass);

            if (!layer.drawsGlass && !endsScene)
            {
                sceneDraws.culledDraws += layer.culledDraws;
                sceneDraws.culledInstances += layer.culledInstances;
                continue;
            }

            auto readsCopy =
                layer.drawsGlass || (isLast && drawsAfterCopy.blendedReadsCopy);
            auto copied = readsCopy && sceneColourPyramid.build(frame, target);
            drawPart(behindPass,
                     ScenePart::afterCopy,
                     copied ? &sceneColourPyramid : nullptr,
                     index);
        }
    }

    const auto* scene = &expandedScene(frame, target);
    skinDrawnApart = false;
    resolveWeight = 0.f;
    hairAlphaFrame.reset();
    tracedThisFrame = false;
    occludedThisFrame = false;
    overlayTracedThisFrame = false;

    if (options.lightShafts.enabled)
        scene = &lightShaftsOver(frame, *scene, model, camera, options, aspect);

    if (const auto* motion = gBufferTargets.getMotion();
        motion != nullptr && temporal.resolve(frame, *scene, *motion, antialiasing))
        scene = temporal.getResult();

    if (const auto* motion = gBufferTargets.getMotion(); motion != nullptr)
        focusDepth.resolve(frame, *scene, *motion, focusDepthResolve);

    if (const auto* motion = gBufferTargets.getMotion();
        upscales && motion != nullptr && gBufferTargets.getSurface() != nullptr
        && upscaler.upscale(frame, *scene, *gBufferTargets.getSurface(), *motion))
        scene = upscaler.getResult();

    temporalResolveFailed = (antialiasing.enabled && scene != temporal.getResult())
                            || (upscales && scene != upscaler.getResult());

    if (options.drawsOverScene())
        scene = &effectsOver(frame, *scene, model, camera, options, aspect);

    const auto* resolvedDepth = focusesOnHair && !focusSeesPastGlass
                                    ? (upscales ? focusDepth : temporal).getHistory()
                                    : nullptr;

    if (const auto* motion = focusSeesPastGlass ? gBufferTargets.getMotionSnapshot()
                                                : gBufferTargets.getMotion();
        motion != nullptr && options.depthOfField.enabled
        && focus.render(frame,
                        *scene,
                        resolvedDepth != nullptr ? *resolvedDepth : *motion,
                        options.depthOfField,
                        resolvedDepth != nullptr
                            ? Blocks::FocusDepth::TemporalHistory
                            : Blocks::FocusDepth::Motion))
        scene = focus.getResult();

    particleView.lens = options.depthOfField;
    particleView.sceneDepth = particlesSeePastGlass
                                  ? gBufferTargets.getMotionSnapshot()
                                  : gBufferTargets.getMotion();

    if (drawsGBuffer
        && particles.drawOver(frame,
                              *scene,
                              particleFieldsOf(options),
                              particleView,
                              particleLighting(model, options)))
        scene = particles.getResult();

    if (const auto* motion = gBufferTargets.getMotion();
        motion != nullptr && options.motionBlur.enabled
        && shutterBlur.render(frame, *scene, *motion, options.motionBlur))
        scene = shutterBlur.getResult();

    if (waterDrawnThisFrame)
        if (const auto* seen = waterRenderer.drawLens(
                frame,
                waterFrameFor(camera, options, scene->width(), scene->height()),
                {.scene = *scene,
                 .motion = *gBufferTargets.getMotion(),
                 .environment = pbrEnvironment(options),
                 .sun = waterSunOf(model)}))
            scene = seen;

    exposureChain.render(frame, *scene, options.autoExposure);
    auto streaks =
        options.lens.enabled ? options.lens.streaks : Blocks::LensStreakSettings {};
    auto withBloom = bloomChain.render(frame, *scene, options.bloom, streaks);

    auto& tonemap = tonemapShaderFor({GPU::pixelFormatFor(frame.drawableFormat()),
                                      std::max(options.targetSampleCount, 1),
                                      options.tonemapper,
                                      withBloom});
    tonemap.hdrImage = *scene;
    tonemap.exposure = options.exposure;
    exposureChain.setUniforms(
        tonemap.autoExposure, 1.f, *scene, options.autoExposure);
    tonemap.grading.set(options.colourGrading);
    tonemap.lens.set(Blocks::packLens(
        options.lens, scene->width(), scene->height(), options.timeSeconds));

    if (withBloom)
        bloomChain.setComposite(tonemap.bloom, options.bloom.intensity);

    {
        auto tonemapPass = GPU::RenderPassDescriptor {};
        tonemapPass.label = "Tonemap";
        auto pass = frame.beginPass(tonemapPass);
        pass.draw(tonemap);
    }

    previousFrame.wind = Blocks::windMomentAt(options.wind, options.timeSeconds);

    if (drawsGBuffer)
        rememberFrame(model,
                      camera,
                      deformation,
                      static_cast<float>(width) / static_cast<float>(height),
                      options.timeSeconds);

    projectionJitter = {};
}

void Renderer::captureReflectionProbe(GPU::Frame& frame,
                                      const GpuModel& model,
                                      const SceneCamera& camera,
                                      float aspect,
                                      Span<const ShadowCaster> casters,
                                      const RenderOptions& options,
                                      const ModelDeformation& deformation,
                                      ProbeCapture how)
{
    auto inSteps = how == ProbeCapture::inSteps;

    if (inSteps && awaitsPipelines())
        return;

    auto captured = options;
    captured.unlit = false;

    auto drawsScene = !inSteps || probe->nextStepDrawsScene(model.uploadId);
    auto cascadesFollowCamera =
        drawsScene && !shadowMaps.lastFrame().cascades.empty();

    if (cascadesFollowCamera)
    {
        // The faces measure view depth from the probe, not from this camera, so
        // the first cascade has to hold the whole scene. The count stays, as
        // changing it would make the maps anew.
        auto wholeScene = options.shadows;
        auto cascadeCount =
            std::clamp(wholeScene.cascadeCount, 1, maxShadowCascades);
        auto outside = cameraOutside(model.bounds, cascadeCount);
        wholeScene.maxDistance = outside.farPlane;
        wholeScene.splitBlend = 0.f;
        shadowMaps.render(frame, model, casters, outside, 1.f, wholeScene);
    }

    auto jitter = std::exchange(projectionJitter, Vec2 {});
    auto weight = std::exchange(resolveWeight, 0.f);
    auto alphaFrame = std::exchange(hairAlphaFrame, std::nullopt);

    auto sampleCount = sceneSampleCountFor(options);
    auto drawFace =
        [&](GPU::RenderPass& pass, const SceneCamera& faceCamera, int faceSamples)
    {
        leftDrawsForLater = false;
        drawScenePart(pass,
                      model,
                      faceCamera,
                      GPU::pixelFormatFor(hdrFormat),
                      faceSamples,
                      captured,
                      deformation,
                      ScenePart::everything,
                      nullptr,
                      0);
        return !leftDrawsForLater;
    };

    if (inSteps)
    {
        auto scope = GPU::AsyncPipelines::Scope {GPU::Device::shared()};
        pipelineTime.emplace();
        probe->captureStep(
            frame, model.uploadId, sampleCount, options.clearColor, drawFace);
        pipelineTime.reset();
    }
    else
    {
        probe->capture(
            frame, model.uploadId, sampleCount, options.clearColor, drawFace);
    }

    projectionJitter = jitter;
    resolveWeight = weight;
    hairAlphaFrame = alphaFrame;

    if (cascadesFollowCamera)
    {
        shadowMaps.forgetMaps();
        shadowMaps.render(frame, model, casters, camera, aspect, options.shadows);
    }
}

Mat4 Renderer::jitteredProjection(const SceneCamera& camera, float aspect) const
{
    auto projection = camera.projection(aspect);

    if (projectionJitter.x == 0.f && projectionJitter.y == 0.f)
        return projection;

    return Mat4::translation({projectionJitter.x, projectionJitter.y, 0.f})
           * projection;
}

void Renderer::drawGBuffer(GPU::Frame& frame,
                           const GpuModel& model,
                           const SceneCamera& camera,
                           const RenderOptions& options,
                           const ModelDeformation& deformation,
                           int width,
                           int height,
                           bool sampleableDepth)
{
    if (!gBufferTargets.prepare(width, height, sampleableDepth))
    {
        previousFrame.valid = false;
        return;
    }

    auto aspect = static_cast<float>(width) / static_cast<float>(height);
    auto current = camera.projection(aspect) * camera.view;
    auto jittered = jitteredProjection(camera, aspect) * camera.view;
    auto hasPrevious =
        previousFrame.valid
        && previousFrame.worldMatrices.size() == model.instances.size();
    auto previousViewProjection =
        hasPrevious ? previousFrame.viewProjection : current;
    auto water = Blocks::waterValues(options.water, options.timeSeconds);

    const auto fallbackMaterial = GpuMaterial {};
    cullToCamera(culler, options, jittered, camera, height);
    auto lists = collectDrawLists(model,
                                  camera.view,
                                  fallbackMaterial,
                                  deformation,
                                  WantedDraws::together,
                                  options.unlit,
                                  culler,
                                  [&](const GpuMaterial& material)
                                  { return windFor(material, options); });

    struct StreamedPalettes
    {
        GPU::BufferRange current;
        GPU::BufferRange previous;
        bool mirrored = false;
        bool written = false;
    };

    auto palettes = Vector<StreamedPalettes> {};
    palettes.resize(model.instances.size(), StreamedPalettes {});

    auto indexOf = [&](const DrawInstance& instance)
    { return static_cast<int>(&instance - model.instances.data()); };

    auto palettesFor = [&](const DrawInstance& instance) -> const StreamedPalettes&
    {
        auto index = indexOf(instance);
        auto& entry = palettes[index];

        if (!entry.written)
        {
            auto palette = mergedPalette(
                instance.restPalette, deformation.skinPalette(instance.nodeIndex));
            const auto* previous =
                hasPrevious ? &previousFrame.palettes[index] : nullptr;
            auto previousUsable =
                previous != nullptr && previous->size() == palette.size();

            entry.current = streamPalette(palette);
            entry.previous =
                previousUsable ? streamPalette(*previous) : entry.current;
            entry.mirrored = palette[0].linearDeterminant() < 0.f;
            entry.written = true;
        }

        return entry;
    };

    auto drawItem = [&](GPU::RenderPass& pass, const DrawItem& item)
    {
        const auto& instance = *item.instance;
        const auto& primitive = *item.primitive;
        const auto& material = *item.material;
        auto visible = visibleInstances(item, model, culler);

        if (!visible.any())
            return;

        const auto* palette = item.skinned ? &palettesFor(instance) : nullptr;
        auto paletteMirrored = palette != nullptr && palette->mirrored;
        auto batchMirrored = item.batch != nullptr && item.batch->mirrored;
        auto mirrored = (item.pose.mirrored != paletteMirrored) != batchMirrored;

        auto key = GBufferKey {};
        key.topology = primitive.topology;
        key.cullMode =
            material.doubleSided ? GPU::CullMode::None : GPU::CullMode::Back;
        key.frontFace =
            mirrored ? GPU::Winding::Clockwise : GPU::Winding::CounterClockwise;
        key.features = gBufferFeaturesFor(
            model, material, primitive, item.skinned, item.batch != nullptr);
        key.features.parallax = key.features.parallax && options.parallax;
        key.features.hair = key.features.hair && !options.unlit;

        auto& shader = gBufferShaderFor(key);
        auto index = indexOf(instance);
        shader.modelMatrix = item.pose.worldMatrix;
        // One that was not drawn last frame has no motion of its own, rather
        // than that of growing out of its node's origin.
        auto wasDrawn = hasPrevious
                        && !isVanished(primitive,
                                       item.skinned,
                                       previousFrame.worldMatrices[index],
                                       item.batch);
        shader.previousModelMatrix =
            wasDrawn ? previousFrame.worldMatrices[index] : item.pose.worldMatrix;
        shader.normalMatrix = item.pose.normalMatrix;
        shader.viewProjection = jittered;
        shader.currentViewProjection = current;
        shader.previousViewProjection = previousViewProjection;
        shader.cameraPosition = camera.eye;
        shader.rain.set(options.rainOnGlass,
                        options.timeSeconds,
                        isTransmissive(material, options.unlit));
        shader.water.set(water, isWaterMaterial(model, material, options));
        shader.wetness.set(wetnessFor(material, options),
                           options.timeSeconds,
                           getsWet(material, options.unlit),
                           shelterRecord());
        shader.shelterHeights = shadingTablesFor(model);
        shader.wind.set(item.wind);

        bindGBufferMaterial(shader, model, material, primitive, hairAlphaFrame);
        bindGBufferJointMatrices(
            shader,
            model,
            palette != nullptr ? std::optional {palette->current} : std::nullopt,
            palette != nullptr ? std::optional {palette->previous} : std::nullopt);
        bindGBufferMorphTargets(
            shader, model, primitive, morphWeightsFor(instance, deformation));
        setInstanceTransforms(shader, model, item.batch);
        pass.bind(shader, *primitive.vertexBuffer);
        drawVisible(pass, shader, primitive, item.batch, visible);
    };

    auto drawItems = [&](GPU::RenderPass& pass, const Vector<DrawItem>& items)
    {
        for (const auto& item: items)
            drawItem(pass, item);
    };

    auto drawSkyMotion = [&](GPU::RenderPass& pass)
    {
        if (atmosphereLight.has_value() && options.showSky)
            atmosphereBackground.drawMotion(pass,
                                            {camera.view,
                                             jitteredProjection(camera, aspect),
                                             current,
                                             previousViewProjection});
    };

    auto layered = options.anyRayTracing();
    auto primesDepth = options.primeSceneDepth && sceneSampleCountFor(options) == 1;
    auto solid = Vector<DrawItem> {};
    auto thickGlass = Vector<DrawItem> {};
    auto glass = Vector<DrawItem> {};
    auto focusesThroughAny = false;
    auto looksPastGlass = options.depthOfField.enabled
                          || Blocks::drawsAnyParticles(particleFieldsOf(options));

    for (const auto& item: lists.opaque)
    {
        auto focusesThrough =
            looksPastGlass && isThinClearGlass(*item.material, options.unlit);
        auto seesThrough = drawsBehindTransmission(*item.material, options.unlit);
        auto drawnLast = focusesThrough || (layered && seesThrough);
        focusesThroughAny = focusesThroughAny || focusesThrough;
        (drawnLast                    ? glass
         : seesThrough && primesDepth ? thickGlass
                                      : solid)
            .add(item);
    }

    auto drawsWater = options.waterSurface.enabled;

    if (glass.empty() && thickGlass.empty() && !drawsWater)
    {
        auto pass = gBufferTargets.beginPass(frame);
        drawItems(pass, solid);
        drawSkyMotion(pass);

        if (primesDepth)
            solidMotion = gBufferTargets.getMotion();

        return;
    }

    {
        auto pass = gBufferTargets.beginResumablePass(frame);
        drawItems(pass, solid);
        drawSkyMotion(pass);
    }

    if (!thickGlass.empty())
    {
        if (gBufferTargets.snapshotSolid(frame))
            solidMotion = gBufferTargets.getSolidSnapshot();

        auto pass = gBufferTargets.resumePass(frame);
        drawItems(pass, thickGlass);
    }

    if (glass.empty() && !drawsWater)
        return;

    auto snapshotted = layered ? gBufferTargets.snapshotLayer(frame)
                               : gBufferTargets.snapshotMotion(frame);
    tracesBehindGlass = layered && snapshotted;
    focusSeesPastGlass = focusesThroughAny && snapshotted;
    particlesSeePastGlass = snapshotted && !drawsWater;

    if (primesDepth && thickGlass.empty() && snapshotted)
        solidMotion = gBufferTargets.getMotionSnapshot();

    auto pass = gBufferTargets.resumePass(frame);
    drawItems(pass, glass);

    if (!drawsWater || !snapshotted)
        return;

    auto elapsed =
        hasPrevious ? options.timeSeconds - previousFrame.timeSeconds : 0.f;
    waterRenderer.drawGBuffer(
        pass,
        waterFrameFor(camera, options, width, height),
        {.viewProjection = current,
         .previousViewProjection = previousViewProjection,
         .secondsSincePrevious = std::clamp(elapsed, 0.f, longestWaterStep)});
    waterDrawnThisFrame = true;
}

WaterFrame Renderer::waterFrameFor(const SceneCamera& camera,
                                   const RenderOptions& options,
                                   int width,
                                   int height) const
{
    auto aspect = static_cast<float>(width) / static_cast<float>(height);
    return {.water = options.waterSurface,
            .camera = camera,
            .width = width,
            .height = height,
            .jitter = projectionJitter,
            .viewProjection = jitteredProjection(camera, aspect) * camera.view,
            .timeSeconds = options.timeSeconds};
}

std::optional<WaterSun> Renderer::waterSunOf(const GpuModel& model)
{
    auto index = firstDirectionalLight(model);

    if (!index.has_value())
        return {};

    const auto& slots = shadowMaps.lastFrame().slots;
    const auto& light = model.lights[*index];
    auto shadowed =
        *index < slots.size() && slots[*index].kind == ShadowKind::Directional;
    return WaterSun {light.direction,
                     light.colour * light.intensity,
                     shadowed ? shadowMaps.drawnCascades() : nullptr};
}

void Renderer::renderCaustics(GPU::Frame& frame,
                              const GpuModel& model,
                              const RenderOptions& options)
{
    waterCaustics.clear();

    const auto& water = options.waterSurface;
    auto sun = firstDirectionalLight(model);

    if (!water.enabled || !sun.has_value()
        || (water.caustics <= 0.f && water.mirroredCaustics <= 0.f))
        return;

    auto settings =
        Blocks::makeCausticSettings(water.origin, water.size, water.causticsQuality);
    settings.level = water.level;
    settings.sunTravel = model.lights[*sun].direction;
    settings.depths = {water.depth * 0.35f, water.depth};
    settings.rippleSteepness = water.rippleSteepness;
    settings.wind = water.wind;
    settings.extinction = water.absorption + water.scattering;
    settings.strength = water.caustics;
    settings.reflectedStrength = water.mirroredCaustics;
    settings.reflectedReach = water.mirroredCausticsReach;

    auto pass = frame.beginCompute("Caustics");
    waterCaustics.render(pass, settings, water.ripples, options.timeSeconds);
}

void Renderer::drawWater(GPU::Frame& frame,
                         const GPU::Texture& target,
                         const GpuModel& model,
                         const SceneCamera& camera,
                         const RenderOptions& options)
{
    const auto* motion = gBufferTargets.getMotionSnapshot();

    if (motion == nullptr || !sceneColourPyramid.build(frame, target))
        return;

    auto environment = pbrEnvironment(options);
    auto surroundings = WaterSurroundings {.scene = sceneColourPyramid,
                                           .motion = *motion,
                                           .environment = environment,
                                           .fallbackCube = *model.fallbackWhiteCube,
                                           .sun = waterSunOf(model),
                                           .reflections = {},
                                           .caustics = waterCaustics.getField(),
                                           .fog = fogFor(options, model),
                                           .resolveWeight = resolveWeight};

    if (const auto* records = traced.overlayResult();
        overlayTracedThisFrame && options.rtReflections && records != nullptr)
    {
        auto traceGrid = traced.overlayGridSize();
        surroundings.reflections = {records, traceGrid.width, traceGrid.height};
    }

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.clear = false;
    descriptor.depthAction = GPU::DepthAction::Resume;
    descriptor.label = "Water";
    auto pass = frame.beginPass(target, descriptor);
    waterRenderer.drawScene(
        pass,
        waterFrameFor(camera, options, target.width(), target.height()),
        surroundings,
        GPU::pixelFormatFor(hdrFormat),
        target.sampleCount());
}

Blocks::WindValues Renderer::windFor(const GpuMaterial& material,
                                     const RenderOptions& options) const
{
    if (!options.wind.enabled || !material.sways)
        return {};

    auto now = Blocks::windMomentAt(options.wind, options.timeSeconds);
    return Blocks::windValues(
        options.wind, now, previousFrame.valid ? previousFrame.wind : now);
}

void Renderer::rememberFrame(const GpuModel& model,
                             const SceneCamera& camera,
                             const ModelDeformation& deformation,
                             float aspect,
                             float timeSeconds)
{
    previousFrame.timeSeconds = timeSeconds;
    previousFrame.model = &model;
    previousFrame.valid = gBufferTargets.isValid();
    previousFrame.viewProjection = camera.projection(aspect) * camera.view;
    previousFrame.worldMatrices.clear();
    previousFrame.palettes.clear();

    for (const auto& instance: model.instances)
    {
        previousFrame.worldMatrices.add(poseOf(instance, deformation).worldMatrix);
        previousFrame.palettes.add(
            instance.isSkinned()
                ? mergedPalette(instance.restPalette,
                                deformation.skinPalette(instance.nodeIndex))
                : Vector<Mat4> {});
    }
}

const Blocks::GBufferTargets& Renderer::gBuffer() const
{
    return gBufferTargets;
}

const Blocks::TemporalAntialiasing& Renderer::temporalAntialiasing() const
{
    return temporal;
}

const Blocks::TemporalUpscaling& Renderer::temporalUpscaling() const
{
    return upscaler;
}

const Blocks::AutoExposure& Renderer::autoExposure() const
{
    return exposureChain;
}

namespace
{
template <typename Program>
ProgramPrecompilation describeProgram(const std::string& name,
                                      const Program& program,
                                      const GPU::OverrideValues& overrides)
{
    return {.program = name,
            .variant = describeOverrides(overrides),
            .precompiled = program.isPrecompiled(overrides)};
}
} // namespace

Vector<ProgramPrecompilation> Renderer::describePrecompilation() const
{
    auto described = Vector<ProgramPrecompilation> {};

    for (const auto& entry: pipelines)
        described.add(
            describeProgram(pbrShaderName(entry.key.output, entry.key.shadingRate),
                            *entry.shader,
                            entry.key.features.overrides(entry.key.output)));

    if (skinLayers.wasComposited())
        described.add({.program = "SkinCompositeShader",
                       .variant = "defaults",
                       .precompiled = skinLayers.isPrecompiled()});

    for (const auto& entry: gBufferPipelines)
        described.add(describeProgram(
            "GBufferShader", *entry.shader, entry.key.features.overrides()));

    for (const auto& entry: shadowMaps.describePrecompilation())
        described.add({.program = "ShadowCasterShader",
                       .variant = describeOverrides(entry.features.overrides()),
                       .precompiled = entry.precompiled});

    for (const auto& entry: tonemapShaders)
        if (entry.shader)
            described.add(describeProgram(
                entry.key.withBloom ? "TonemapShader (with bloom)" : "TonemapShader",
                *entry.shader,
                makeTonemapOverrides(entry.key.tonemapper)));

    for (const auto& entry: waterRenderer.describePrecompilation())
        described.add({.program = entry.program,
                       .variant = "defaults",
                       .precompiled = entry.precompiled});

    return described;
}

const Blocks::TracedLighting& Renderer::tracedLighting() const
{
    return traced;
}

const Blocks::ScreenOcclusion& Renderer::screenOcclusion() const
{
    return occlusion;
}

const Blocks::LightShafts& Renderer::lightShafts() const
{
    return shafts;
}

const Blocks::DepthOfField& Renderer::depthOfField() const
{
    return focus;
}

const Blocks::MotionBlur& Renderer::motionBlur() const
{
    return shutterBlur;
}

void Renderer::resetTemporalHistory()
{
    temporal.resetHistory();
    upscaler.resetHistory();
    focusDepth.resetHistory();
    exposureChain.resetHistory();
    traced.resetHistory();
    shadowMaps.forgetMaps();
    previousFrame.valid = false;
}

Blocks::TracedLightingSettings RenderOptions::tracedLightingSettings() const
{
    auto settings = Blocks::TracedLightingSettings {};
    settings.reflections = rtReflections;
    settings.shadows = rtShadows;
    settings.occlusion = rtAo;
    settings.globalIllumination = rtGlobalIllumination;
    settings.tier = rayTracingTier;
    settings.occlusionRadius = rtAoRadius;
    settings.globalIlluminationReach = rtGlobalIlluminationReach;
    settings.globalIlluminationClamp = rtGlobalIlluminationClamp;
    return settings;
}

void Renderer::traceLighting(GPU::Frame& frame,
                             const GpuModel& model,
                             const SceneCamera& camera,
                             const RenderOptions& options,
                             const ModelDeformation& deformation,
                             float aspect)
{
    const auto& geometry = model.traceGeometry;

    if (geometry.empty() || gBufferTargets.getMotion() == nullptr)
        return;

    if (tracedModel != &model || tracedUpload != model.uploadId
        || !traced.hasScene())
    {
        tracedModel = nullptr;
        traced.resetHistory();

        if (!tracedInstances)
            tracedInstances = makeOwned<PosedTraceInstances>();

        if (!traced.setScene(
                geometry.scene,
                Span<const Blocks::TraceMaterial>(geometry.materials.data(),
                                                  geometry.materials.size())))
            return;

        tracedModel = &model;
        tracedUpload = model.uploadId;
        tracedInstances->reset(model);
    }

    if (tracedInstances->pose(model, deformation))
        traced.updateInstances(tracedInstances->get());

    traced.updateMaterials(Span<const Blocks::TraceMaterial>(
        geometry.materials.data(), geometry.materials.size()));
    traced.setLights(
        Span<const PunctualLight>(model.lights.data(), model.lights.size()));

    auto environment = pbrEnvironment(options);
    auto tint = environment.specularIntensity();
    traced.setEnvironment({environment.specularCube,
                           environment.specularMaxLevel,
                           Vec3 {tint, tint, tint}});

    auto traceCamera =
        Blocks::TraceCamera::fromView(camera.view, camera.verticalFov, aspect);
    auto settings = options.tracedLightingSettings();

    const auto* behindSurface = gBufferTargets.getSurfaceSnapshot();
    const auto* behindMotion = gBufferTargets.getMotionSnapshot();
    auto layered =
        tracesBehindGlass && behindSurface != nullptr && behindMotion != nullptr;

    auto rendered =
        layered ? traced.render(
                      frame, *behindSurface, *behindMotion, traceCamera, settings)
                : traced.render(frame, gBufferTargets, traceCamera, settings);

    if (!rendered)
        return;

    const auto& channels = traced.shadowLights();
    auto channel = [&](int i)
    { return options.rtShadows ? static_cast<float>(channels[i]) : -1.f; };

    auto bounced = Blocks::tracedSettingsWithinTier(settings).globalIllumination;

    tracedThisFrame = true;
    tracedFrameView = {traceCamera.forward.x,
                       traceCamera.forward.y,
                       traceCamera.forward.z,
                       bounced ? 1.f : 0.f};
    tracedFrameLights = {
        channel(0), channel(1), channel(2), geometry.shadowMapsHoldMore ? 1.f : 0.f};

    overlayTracedThisFrame = layered
                             && traced.renderOverlay(frame,
                                                     *gBufferTargets.getSurface(),
                                                     *gBufferTargets.getMotion(),
                                                     *behindMotion,
                                                     traceCamera,
                                                     settings);
}

void Renderer::occludeFromScreen(GPU::Frame& frame,
                                 const SceneCamera& camera,
                                 const RenderOptions& options,
                                 float aspect)
{
    auto view =
        Blocks::TraceCamera::fromView(camera.view, camera.verticalFov, aspect);
    occludedThisFrame =
        occlusion.render(frame, gBufferTargets, view, options.screenOcclusion);

    if (!occludedThisFrame)
        return;

    tracedFrameView = {view.forward.x, view.forward.y, view.forward.z, 0.f};
    tracedFrameLights = {-1.f, -1.f, -1.f, 0.f};
}

bool Renderer::readsTracedLighting(bool overTracedLayer) const
{
    if (overTracedLayer && tracesBehindGlass)
        return overlayTracedThisFrame;

    return tracedThisFrame || occludedThisFrame;
}

void Renderer::bindTracedLighting(PbrShader& shader,
                                  int targetWidth,
                                  int targetHeight,
                                  bool overTracedLayer)
{
    auto inverseWidth = 1.f / static_cast<float>(std::max(targetWidth, 1));
    auto inverseHeight = 1.f / static_cast<float>(std::max(targetHeight, 1));
    auto overlay = overTracedLayer && tracesBehindGlass;
    const auto* result = !readsTracedLighting(overTracedLayer) ? nullptr
                         : overlay           ? traced.overlayResult()
                         : occludedThisFrame ? occlusion.result()
                                             : traced.result();

    if (result != nullptr)
    {
        auto grid = overlay             ? traced.overlayGridSize()
                    : occludedThisFrame ? occlusion.gridSize()
                                        : traced.gridSize();
        shader.traced = *result;
        shader.tracedGrid = Vec4 {static_cast<float>(grid.width),
                                  static_cast<float>(grid.height),
                                  inverseWidth,
                                  inverseHeight};
        shader.tracedLights =
            overlay ? Vec4 {-1.f, -1.f, -1.f, 0.f} : tracedFrameLights;

        auto view = tracedFrameView;
        view.w = overlay ? 0.f : view.w;
        shader.tracedView = view;
        return;
    }

    if (!neutralTraced)
    {
        const auto records = Array<float, 12> {
            0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, -1.f, 0.f, 0.f, 0.f};
        neutralTraced = GPU::Device::shared().makeBuffer(
            records.data(), sizeof(float) * 12, GPU::BufferUsage::Storage);
    }

    shader.traced = *neutralTraced;
    shader.tracedGrid = Vec4 {1.f, 1.f, inverseWidth, inverseHeight};
    shader.tracedLights = Vec4 {-1.f, -1.f, -1.f, 0.f};
    shader.tracedView = Vec4 {0.f, 0.f, -1.f, 0.f};
}

const GPU::Texture& Renderer::lightShaftsOver(GPU::Frame& frame,
                                              const GPU::Texture& scene,
                                              const GpuModel& model,
                                              const SceneCamera& camera,
                                              const RenderOptions& options,
                                              float aspect)
{
    const auto* motion = gBufferTargets.getMotion();

    if (motion == nullptr)
        return scene;

    const auto& slots = shadowMaps.lastFrame().slots;
    auto* cascades = shadowMaps.drawnCascades();
    auto* spots = shadowMaps.drawnSpots();
    auto lights = Blocks::LightShaftLights {};
    lights.caustics = waterCaustics.getField();

    for (int i = 0; i < model.lights.size(); ++i)
    {
        const auto& light = model.lights[i];
        auto slot = i < slots.size() ? slots[i] : ShadowSlot {};
        auto radiance = light.colour * light.intensity;

        if (light.type == LightType::Directional && !lights.sun.has_value())
        {
            auto sun = Blocks::LightShaftSun {};
            sun.travel = light.direction;
            sun.radiance = radiance;
            sun.shadow = slot.kind == ShadowKind::Directional ? cascades : nullptr;
            lights.sun = sun;
        }
        else if (light.type == LightType::Spot)
        {
            auto cone = spotConeFactors(light);
            auto spot = Blocks::LightShaftSpot {};
            spot.position = light.position;
            spot.axis = light.direction;
            spot.radiance = radiance;
            spot.coneScale = cone.scale;
            spot.coneOffset = cone.offset;
            spot.range = light.range;
            spot.shadow = slot.kind == ShadowKind::Spot ? spots : nullptr;
            spot.layer = slot.kind == ShadowKind::Spot ? slot.layer : -1;
            lights.addSpot(spot);
        }
    }

    auto traceCamera =
        Blocks::TraceCamera::fromView(camera.view, camera.verticalFov, aspect);

    if (shafts.render(
            frame, scene, *motion, traceCamera, lights, options.lightShafts))
        return *shafts.getResult();

    return scene;
}

Blocks::ParticleLighting Renderer::particleLighting(const GpuModel& model,
                                                    const RenderOptions& options)
{
    auto environment = pbrEnvironment(options);
    const auto& mean = environment.irradiance.coefficients[0];

    auto lighting = Blocks::ParticleLighting {};
    lighting.lights = {model.lights.data(), model.lights.size()};
    lighting.ambient = Vec3 {mean.x, mean.y, mean.z} * environment.intensity;

    const auto& slots = shadowMaps.lastFrame().slots;

    for (int i = 0; i < model.lights.size(); ++i)
    {
        if (model.lights[i].type != LightType::Directional)
            continue;

        if (i < slots.size() && slots[i].kind == ShadowKind::Directional)
            lighting.sunShadow = shadowMaps.drawnCascades();

        break;
    }

    return lighting;
}

void Renderer::drawSky(GPU::RenderPass& pass,
                       const Mat4& view,
                       const Vec3& eye,
                       const Blocks::FogSettings& fog,
                       const Mat4& projection,
                       GPU::PixelFormat colorFormat,
                       int sampleCount,
                       const RenderOptions& options)
{
    if (!options.showSky)
        return;

    auto skyOptions = SkyOptions {};
    skyOptions.colorFormat = colorFormat;
    skyOptions.sampleCount = sampleCount;
    skyOptions.depth = true;
    skyOptions.intensity = options.environmentIntensity;
    skyOptions.blur = options.skyBlur;
    skyOptions.resolveWeight = resolveWeight;
    skyOptions.fog = fog;
    skyOptions.eye = eye;

    if (atmosphereLight.has_value())
        atmosphereBackground.draw(
            pass, *atmosphereLight, view, projection, skyOptions);
    else if (environmentLighting.has_value())
        sky.draw(pass, *environmentLighting, view, projection, skyOptions);
}

void Renderer::drawScene(GPU::RenderPass& pass,
                         const GpuModel& model,
                         const SceneCamera& camera,
                         GPU::PixelFormat colorFormat,
                         int sampleCount,
                         const RenderOptions& options,
                         const ModelDeformation& deformation)
{
    culler.beginFrame();
    prepareShelter(options);
    drawScenePart(pass,
                  model,
                  camera,
                  colorFormat,
                  sampleCount,
                  options,
                  deformation,
                  ScenePart::everything,
                  nullptr,
                  0);
}

bool Renderer::drawSkinLayers(GPU::Frame& frame,
                              const GpuModel& model,
                              const SceneCamera& camera,
                              const RenderOptions& options,
                              const ModelDeformation& deformation,
                              const GPU::Texture& target)
{
    const auto* skin = firstSpreadSkin(model);
    auto width = target.width();
    auto height = target.height();

    if (skin == nullptr || target.sampleCount() != 1 || !spreadsSkinLight(options)
        || !skinLayers.prepareComposite(GPU::pixelFormatFor(hdrFormat))
        || !skinLayers.prepare(width, height))
    {
        skinLayers.release();
        return false;
    }

    {
        auto pass = skinLayers.beginPass(frame);
        drawScenePart(pass,
                      model,
                      camera,
                      GPU::pixelFormatFor(SkinLayers::format),
                      1,
                      options,
                      deformation,
                      ScenePart::skinLayers,
                      nullptr,
                      0);
    }

    if (sceneDraws.draws == 0)
        return false;

    auto aspect = static_cast<float>(width) / static_cast<float>(height);
    skinLayers.spreadLight(
        frame,
        camera.projection(aspect),
        {.scatterRadius = skin->extensions.surface.skinScatterRadius});
    return true;
}

int Renderer::drawScenePart(GPU::RenderPass& pass,
                            const GpuModel& model,
                            const SceneCamera& camera,
                            GPU::PixelFormat colorFormat,
                            int sampleCount,
                            const RenderOptions& options,
                            const ModelDeformation& deformation,
                            ScenePart part,
                            const SceneColourPyramid* scene,
                            int transmissionLayer)
{
    auto aspect = pass.targetHeight() > 0
                      ? static_cast<float>(pass.targetWidth())
                            / static_cast<float>(pass.targetHeight())
                      : 1.f;
    auto viewMatrix = camera.view;
    auto projection = jitteredProjection(camera, aspect);
    auto viewProjection = projection * viewMatrix;
    auto cameraPosition = camera.eye;
    auto fog = fogFor(options, model);
    auto water = Blocks::waterValues(options.water, options.timeSeconds);
    auto drawsShadows = options.shadows.enabled && shadowMaps.hasMaps();
    auto environmentForDraws = pbrEnvironment(options);

    const auto fallbackMaterial = GpuMaterial {};
    cullToCamera(culler, options, viewProjection, camera, pass.targetHeight());
    auto drawsSkinLayers = part == ScenePart::skinLayers;
    auto wanted =
        part == ScenePart::everything || drawsSkinLayers ? WantedDraws::together
        : part == ScenePart::beforeCopy ? WantedDraws::transmissiveApart
                                        : WantedDraws::transmissiveAndBlended;
    auto lists = collectDrawLists(model,
                                  viewMatrix,
                                  fallbackMaterial,
                                  deformation,
                                  wanted,
                                  options.unlit,
                                  culler,
                                  [&](const GpuMaterial& material)
                                  { return windFor(material, options); });

    if (part != ScenePart::afterCopy)
    {
        sceneDraws = {};
        sceneDraws.culledDraws = lists.culled;
        sceneDraws.culledInstances = lists.culled;
        sceneDraws.shadows = shadowMaps.lastFrame().counts;
    }

    auto transmissionLayers = assignTransmissionLayers(
        lists.transmissive, camera.projection(aspect) * viewMatrix);

    if (part == ScenePart::afterCopy && scene != nullptr
        && scene->buffer() != nullptr)
    {
        sceneDraws.sceneColourCopied = true;
        ++sceneDraws.transmissionLayers;
    }

    auto caustics = options.waterSurface.enabled ? waterCaustics.getField()
                                                 : Blocks::CausticField {};
    auto causticSun = firstDirectionalLight(model).value_or(0);
    auto palettes = Vector<StreamedPalette> {};
    palettes.resize(model.instances.size(), StreamedPalette {});

    auto paletteFor = [&](const DrawInstance& instance) -> const StreamedPalette&
    {
        auto& entry = palettes[static_cast<int>(&instance - model.instances.data())];

        if (!entry.written)
        {
            auto palette = mergedPalette(
                instance.restPalette, deformation.skinPalette(instance.nodeIndex));
            entry.range = streamPalette(palette);
            entry.mirrored = palette[0].linearDeterminant() < 0.f;
            entry.written = true;
        }

        return entry;
    };

    auto drawList = [&](const Vector<DrawItem>& items)
    {
        for (const auto& item: items)
        {
            const auto& instance = *item.instance;
            const auto& primitive = *item.primitive;
            const auto& material = *item.material;
            auto isApart =
                (drawsSkinLayers || skinDrawnApart) && isSpreadSkin(material);

            if (drawsSkinLayers && !isApart)
                continue;

            auto visible = visibleInstances(item, model, culler);
            sceneDraws.culledInstances += visible.culled;

            if (!visible.any())
            {
                ++sceneDraws.culledDraws;
                continue;
            }

            if (isApart && !drawsSkinLayers)
            {
                ++sceneDraws.draws;
                sceneDraws.instances += visible.count;
                continue;
            }

            const auto* palette = item.skinned ? &paletteFor(instance) : nullptr;
            auto paletteMirrored = palette != nullptr && palette->mirrored;
            auto batchMirrored = item.batch != nullptr && item.batch->mirrored;
            auto mirrored = (item.pose.mirrored != paletteMirrored) != batchMirrored;

            auto isBlend = material.alphaMode == AlphaMode::Blend;
            auto overTracedLayer = drawsBehindTransmission(material, options.unlit);

            auto key = PipelineKey {};
            key.colorFormat = colorFormat;
            key.sampleCount = sampleCount;
            key.topology = primitive.topology;
            key.cullMode =
                material.doubleSided ? GPU::CullMode::None : GPU::CullMode::Back;
            key.frontFace =
                mirrored ? GPU::Winding::Clockwise : GPU::Winding::CounterClockwise;
            key.blendMode =
                isBlend ? GPU::BlendMode::AlphaBlend : GPU::BlendMode::None;
            key.depthWrite = !isBlend;
            key.shadingRate = shadingRateFor(options, sampleCount);
            key.output = drawsSkinLayers ? PbrOutput::SkinLayers : PbrOutput::Colour;
            key.features = pbrFeaturesFor(
                model, material, environmentForDraws, colorFormat, options.unlit);
            key.features.parallax = key.features.parallax && options.parallax;
            key.features.skinning = item.skinned;
            key.features.morphTargets = primitive.hasMorphTargets();
            key.features.shadows = drawsShadows && !key.features.unlit;
            key.features.instances = item.batch != nullptr;
            auto isHair = key.features.surfaceModel == SurfaceModel::Hair;
            key.features.reducedHair = isHair && drawsReducedHair(options);
            key.features.multiscatter =
                options.multiscatterSpecular && !key.features.unlit && !isHair;
            key.features.screenOcclusion = occludedThisFrame && !key.features.unlit;
            key.features.tracedLighting = readsTracedLighting(overTracedLayer)
                                          && !occludedThisFrame
                                          && !key.features.unlit;
            key.features.weather = hasWeather(options);

            if (leavesForLater(key))
                continue;

            auto& shader = shaderFor(key);
            shader.modelMatrix = item.pose.worldMatrix;
            shader.normalMatrix = item.pose.normalMatrix;
            shader.viewProjection = viewProjection;
            shader.cameraPosition = cameraPosition;
            shader.haze.set(fog);
            shader.rain.set(options.rainOnGlass,
                            options.timeSeconds,
                            isTransmissive(material, options.unlit));
            shader.water.set(water, isWaterMaterial(model, material, options));
            shader.wind.set(item.wind);
            bindMaterial(shader,
                         model,
                         material,
                         primitive.morphTargetCount,
                         options.specularAntialiasing,
                         resolveWeight,
                         options.worldUnitsPerMetre,
                         hairAlphaFrame);
            bindMorphTargets(
                shader, model, primitive, morphWeightsFor(instance, deformation));

            if (palette != nullptr)
                bindJointMatrices(shader, palette->range);
            else
                bindNoJointMatrices(shader, model);

            bindLights(shader, model, options.lightCutoff);
            shader.shadingTables = shadingTablesFor(model);
            shader.wetness.set(wetnessFor(material, options),
                               options.timeSeconds,
                               getsWet(material, options.unlit),
                               shelterRecord());
            shader.caustics.set(caustics);
            shader.causticLight =
                Vec4 {static_cast<float>(causticSun), 0.f, 0.f, 0.f};

            if (caustics.isOn())
                shader.shadingTables = *caustics.buffer;

            bindEnvironment(shader, model, environmentForDraws);
            bindSceneColour(shader, model, scene);
            shadowMaps.bind(shader, model);
            bindTracedLighting(
                shader, pass.targetWidth(), pass.targetHeight(), overTracedLayer);
            setInstanceTransforms(shader, model, item.batch);

            pass.bind(shader, *primitive.vertexBuffer);
            drawVisible(pass, shader, primitive, item.batch, visible);
            ++sceneDraws.draws;
            sceneDraws.instances += visible.count;

            if (drawsBehindTransmission(material, options.unlit))
                ++sceneDraws.transmissiveDraws;
        }
    };

    if (drawsSkinLayers)
    {
        drawList(lists.opaque);
        return transmissionLayers;
    }

    if (part != ScenePart::afterCopy)
    {
        if (skinDrawnApart)
            skinLayers.composite(pass);

        drawList(lists.opaque);
        drawSurfaceMarks(
            pass, viewProjection, cameraPosition, colorFormat, sampleCount, options);
        drawSky(pass,
                viewMatrix,
                cameraPosition,
                fog,
                projection,
                colorFormat,
                sampleCount,
                options);
    }

    if (part == ScenePart::everything)
    {
        drawList(lists.transmissive);
        drawList(lists.blended);
    }

    if (part == ScenePart::afterCopy)
    {
        drawList(drawsInLayer(lists.transmissive, transmissionLayer));

        if (transmissionLayer == transmissionLayers - 1)
            drawList(lists.blended);
    }

    return transmissionLayers;
}

const SceneColourPyramid& Renderer::sceneColour() const
{
    return sceneColourPyramid;
}

const Blocks::Bloom& Renderer::bloom() const
{
    return bloomChain;
}
} // namespace EACPModels::Render
