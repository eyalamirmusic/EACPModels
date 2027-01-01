#include "ShadowRenderer.h"

#include "../BindingPacking.h"
#include "../Deformation.h"
#include "../Shaders/PbrShader.h"
#include "../Shaders/ShadowCasterShader.h"
#include "ShadowLayout.h"

#include <EACPModels/Lighting/Directions.h>
#include <EACPModelsBlocks/Shadows/ShadowReceiver.h>

#include <algorithm>
#include <cstdint>

namespace EACPModels::Render
{
namespace
{
constexpr auto recordWidth = 4;
constexpr auto shadowPassLabel = "shadow map";

// The cascades ShadowSettings::farCascadeInterval draws by turns, and how much
// wider than their slices they are fitted for it.
constexpr auto firstFarCascade = 2;
constexpr auto farCascadePadding = 0.05f;

int farCascadeInterval(const ShadowSettings& settings)
{
    return settings.reuseMaps ? std::max(settings.farCascadeInterval, 1) : 1;
}

float cascadeMargin(const ShadowSettings& settings)
{
    return settings.reuseMaps ? std::max(settings.cascadeMargin, 0.f) : 0.f;
}

bool isBlown(const ShadowCaster& caster)
{
    return caster.wind.moments.x != 0.f;
}

// Whether a light turned by no more than half a degree.
bool isSameHeading(const Vec3& before, const Vec3& now)
{
    constexpr auto sameHeading = 0.99996f;
    return dot(normalize(before), normalize(now)) >= sameHeading;
}

ShadowViewVolume localVolume(const Mat4& viewProjection,
                             int mapGeneration,
                             const GpuModel& model,
                             const ShadowSettings& settings)
{
    return {.viewProjection = viewProjection,
            .cullCasters = settings.cullCasters,
            .mapGeneration = mapGeneration,
            .modelUpload = model.uploadId};
}

bool castsShadow(const ShadowCaster& caster)
{
    const auto& primitive = *caster.primitive;
    auto triangles = primitive.topology == GPU::PrimitiveTopology::Triangles
                     || primitive.topology == GPU::PrimitiveTopology::TriangleStrip;
    return triangles && !caster.material->letsLightThrough()
           && primitive.vertexBuffer.has_value() && primitive.vertexBuffer->isValid()
           && primitive.vertexCount > 0;
}

// The scene's bounds with room for what animation moves past them.
Bounds paddedBounds(const Bounds& bounds)
{
    if (bounds.empty())
        return bounds;

    auto pad = length(bounds.size()) * 0.05f + 0.01f;
    auto result = bounds;
    result.include(bounds.minimum - Vec3 {pad, pad, pad});
    result.include(bounds.maximum + Vec3 {pad, pad, pad});
    return result;
}

Blocks::ShadowCasterBias casterBiasOf(const ShadowSettings& settings)
{
    return {.constant = settings.depthBiasConstant,
            .slope = settings.depthBiasSlope};
}

// The filter's radius in uv for a map of mapSize texels, so the 3x3 grid's
// taps fall filterStep texels apart.
float filterRadiusInUv(const ShadowSettings& settings, int mapSize)
{
    auto size = static_cast<float>(std::max(mapSize, 1));
    return settings.filterStep / size / Blocks::nineTapSpacing;
}

Blocks::CascadedShadowMapSettings cascadeMapSettings(const ShadowSettings& settings,
                                                     int numCascades)
{
    auto result = Blocks::CascadedShadowMapSettings {};
    result.size = settings.directionalMapSize;
    result.filter = pbrShadowFilter;
    result.numCascades = numCascades;
    result.shadowDistance = settings.maxDistance;
    result.splitBlend = settings.splitBlend;
    result.blendBand = 0.f;
    result.normalOffsetTexels = settings.normalOffset;
    result.filterRadiusTexels = settings.filterStep / Blocks::nineTapSpacing;
    result.depthBiasConstant = settings.depthBiasConstant;
    result.depthBiasSlope = settings.depthBiasSlope;
    return result;
}

// The cascades as the blocks keep them: each slice from where the last ended,
// switching at its far end with no blend.
Vector<Blocks::ShadowCascadeFit> cascadeFitsOf(const Vector<ShadowCascade>& cascades,
                                               const SceneCamera& camera)
{
    auto fits = Vector<Blocks::ShadowCascadeFit> {};
    auto nearDistance = camera.nearPlane;

    for (const auto& cascade: cascades)
    {
        auto fit = Blocks::ShadowCascadeFit {};
        fit.viewProjection = cascade.viewProjection;
        fit.texelWorldSize = cascade.texelWorldSize;
        fit.nearDistance = nearDistance;
        fit.farDistance = cascade.farDistance;
        fit.blendStartDistance = cascade.farDistance;
        fits.add(fit);
        nearDistance = cascade.farDistance;
    }

    return fits;
}

void putRecord(Vector<float>& data, unsigned record, const Vec4& value)
{
    for (int i = 0; i < recordWidth; ++i)
        data[static_cast<int>(record) * recordWidth + i] = value[i];
}

void putMatrix(Vector<float>& data, unsigned firstRecord, const Mat4& matrix)
{
    for (int column = 0; column < 4; ++column)
        putRecord(data,
                  firstRecord + static_cast<unsigned>(column),
                  matrix.column(column));
}

float slotKind(ShadowKind kind)
{
    return static_cast<float>(static_cast<int>(kind));
}

const PunctualLight* lightWithSlot(const Vector<PunctualLight>& lights,
                                   const Vector<ShadowSlot>& slots,
                                   ShadowKind kind,
                                   int layer)
{
    for (int i = 0; i < std::min(lights.size(), slots.size()); ++i)
        if (slots[i].kind == kind && slots[i].layer == layer)
            return &lights[i];

    return nullptr;
}

void dropSlots(Vector<ShadowSlot>& slots, ShadowKind kind)
{
    for (auto& slot: slots)
        if (slot.kind == kind)
            slot = {};
}

int sliceCount(const GPU::Texture& texture)
{
    return texture.kind() == GPU::TextureType::Cube ? cubeFaceCount
                                                    : texture.arrayLength();
}

void clearDepth(GPU::Frame& frame, const GPU::Texture& target, int slice)
{
    auto pass = Blocks::beginShadowCasterPass(frame, target, slice, shadowPassLabel);
}
} // namespace

ShadowRenderer::ShadowRenderer() = default;
ShadowRenderer::~ShadowRenderer() = default;
ShadowRenderer::ShadowRenderer(ShadowRenderer&&) noexcept = default;
ShadowRenderer& ShadowRenderer::operator=(ShadowRenderer&&) noexcept = default;

const ShadowFrame& ShadowRenderer::lastFrame() const
{
    return frameDrawn;
}

bool ShadowRenderer::hasMaps() const
{
    return frameDrawn.hasMaps() && records.has_value();
}

ShadowCasterShader& ShadowRenderer::casterFor(const CasterKey& key)
{
    for (auto& entry: casterShaders)
        if (entry.key == key)
            return *entry.shader;

    auto shader = makeOwned<ShadowCasterShader>();
    auto desc = Blocks::makeShadowCasterPipeline(key.bias);
    desc.topology = key.topology;

    shader->prepare(desc, key.features.overrides());

    auto* pointer = shader.get();
    casterShaders.add(CasterEntry {key, std::move(shader)});
    return *pointer;
}

void ShadowRenderer::ensureStandIns(GPU::Frame* frame)
{
    if (!standInArray.has_value())
    {
        standInArray = Blocks::makeShadowTarget(
            {.size = 1, .kind = GPU::TextureType::TwoDArray, .layers = 1});
        standInCube =
            Blocks::makeShadowTarget({.size = 1, .kind = GPU::TextureType::Cube});
        standInsCleared = false;
    }

    if (frame == nullptr || standInsCleared)
        return;

    for (const auto* target: {&*standInArray, &*standInCube})
        if (target->isValid())
            for (int slice = 0; slice < sliceCount(*target); ++slice)
                clearDepth(*frame, *target, slice);

    standInsCleared = true;
}

void ShadowRenderer::forgetMaps()
{
    heldWind.reset();

    for (auto& view: cascadeViews)
        view.forget();

    for (auto& view: spotViews)
        view.forget();

    for (auto& view: pointViews)
        view.forget();
}

template <typename BeginPass>
void ShadowRenderer::drawMap(ShadowView& view,
                             const ShadowViewVolume& volume,
                             const BeginPass& beginPass,
                             const GpuModel& model,
                             Span<const ShadowCaster> casters,
                             const ShadowSettings& settings)
{
    if (!view.update(volume, casters) && settings.reuseMaps)
    {
        ++frameDrawn.counts.mapsReused;
        return;
    }

    ++frameDrawn.counts.mapsDrawn;
    auto pass = beginPass();
    drawCasters(pass, view, volume.viewProjection, model, casters, settings);
}

void ShadowRenderer::drawCasters(GPU::RenderPass& pass,
                                 const ShadowView& view,
                                 const Mat4& viewProjection,
                                 const GpuModel& model,
                                 Span<const ShadowCaster> shadowCasters,
                                 const ShadowSettings& settings)
{
    packedTransforms.clear();

    for (const auto& drawn: view.getCasters())
        for (const auto& transform: drawn.transforms)
            packedTransforms.add(transform);

    auto transforms = GPU::BufferRange {};

    if (!packedTransforms.empty())
    {
        if (!culledTransforms)
            culledTransforms =
                makeOwned<GPU::StreamingBuffers>(GPU::BufferUsage::Vertex);

        transforms = culledTransforms->write(
            packedTransforms.data(),
            static_cast<std::int64_t>(packedTransforms.size())
                * sizeof(Blocks::InstanceTransform));
    }

    for (int index = 0; index < static_cast<int>(shadowCasters.size()); ++index)
    {
        const auto& caster = shadowCasters[index];
        const auto& drawn = view.getCasters()[index];
        frameDrawn.counts.culledInstances += drawn.culled;

        if (drawn.count == 0)
        {
            ++frameDrawn.counts.culledDraws;
            continue;
        }

        const auto& primitive = *caster.primitive;
        const auto& material = *caster.material;
        auto masked = material.alphaMode == AlphaMode::Mask;
        auto hasMorphs = primitive.hasMorphTargets();

        auto key = CasterKey {};
        key.topology = primitive.topology;
        key.features.baseColourTexture =
            masked && hasTexture(model, material.baseColour);
        key.features.alphaMasked = masked;
        key.features.skinning = caster.jointPalette.has_value();
        key.features.morphTargets = hasMorphs;
        key.features.instances = caster.instances != nullptr;
        key.bias = casterBiasOf(settings);

        auto& shader = casterFor(key);
        shader.modelMatrix = caster.worldMatrix;
        shader.lightViewProjection = viewProjection;
        shader.wind.set(caster.wind);

        const auto& slot = material.baseColour;
        auto parameters = Array<float, 16> {};
        setColumn(parameters, 0, material.baseColourFactor);
        setColumn(parameters,
                  1,
                  {slot.uvTransform.row0.x,
                   slot.uvTransform.row0.y,
                   slot.uvTransform.row0.z,
                   slot.texCoord == 1 ? 1.f : 0.f});
        setColumn(parameters,
                  2,
                  {slot.uvTransform.row1.x,
                   slot.uvTransform.row1.y,
                   slot.uvTransform.row1.z,
                   0.f});
        setColumn(parameters,
                  3,
                  {masked ? material.alphaCutoff : 0.f,
                   static_cast<float>(primitive.morphTargetCount),
                   0.f,
                   0.f});
        shader.parameters = parameters;

        shader.baseColourSampler = samplerFor(model, slot);
        shader.baseColourTexture = hasTexture(model, slot)
                                       ? model.textures[slot.texture]
                                       : *model.fallbackWhiteTexture;

        if (caster.jointPalette.has_value())
            shader.jointMatrices = *caster.jointPalette;
        else
            shader.jointMatrices = *model.fallbackStorageBuffer;

        auto weights = Array<float, 16> {};

        if (hasMorphs)
        {
            auto active = selectActiveMorphTargets(caster.morphWeights,
                                                   primitive.morphTargetCount);

            for (int i = 0; i < active.size(); ++i)
            {
                weights[i] = active[i].weight;
                weights[maxActiveMorphTargets + i] =
                    static_cast<float>(active[i].target);
            }

            shader.morphDeltas = *primitive.morphDeltaBuffer;
        }
        else
        {
            shader.morphDeltas = *model.fallbackStorageBuffer;
        }

        shader.morphWeights = weights;

        setInstanceTransforms(shader, model, caster.instances);
        pass.bind(shader, *primitive.vertexBuffer);
        ++frameDrawn.counts.draws;
        frameDrawn.counts.instances += drawn.count;

        if (drawn.transforms.empty())
        {
            drawPrimitive(pass, shader, primitive, caster.instances, drawn.level);
            continue;
        }

        transforms.bytes = static_cast<std::int64_t>(drawn.transforms.size())
                           * sizeof(Blocks::InstanceTransform);
        drawPrimitive(pass, shader, primitive, transforms, drawn.count, drawn.level);
        transforms.offset += transforms.bytes;
    }
}

ShadowViewVolume ShadowRenderer::cascadeVolume(const ShadowCascade& cascade,
                                               const GpuModel& model,
                                               const ShadowSettings& settings) const
{
    return {.viewProjection = cascade.viewProjection,
            .smallestRadius = 0.5f * std::max(settings.minCasterTexels, 0.f)
                              * cascade.texelWorldSize,
            .detailError =
                std::max(settings.detailTexelError, 0.f) * cascade.texelWorldSize,
            .cullCasters = settings.cullCasters,
            .mapGeneration = cascadeMaps.getGeneration(),
            .modelUpload = model.uploadId};
}

bool ShadowRenderer::holdsCascade(int index,
                                  const ShadowCascade& fitted,
                                  const PunctualLight& sun,
                                  const GpuModel& model,
                                  const ShadowSettings& settings) const
{
    auto interval = static_cast<std::uint64_t>(farCascadeInterval(settings));

    if (index < firstFarCascade || index >= heldCascades.size()
        || (framesDrawn + static_cast<std::uint64_t>(index)) % interval == 0)
        return false;

    const auto& held = heldCascades[index];
    return isSameHeading(heldSunDirection, sun.direction)
           && cascadeCovers(held, fitted.slice)
           && cascadeViews[index].isFor(cascadeVolume(held, model, settings));
}

bool ShadowRenderer::keepsFit(int index,
                              const ShadowCascade& fitted,
                              const PunctualLight& sun,
                              const GpuModel& model,
                              const ShadowSettings& settings) const
{
    if (cascadeMargin(settings) == 0.f || index >= heldCascades.size())
        return false;

    const auto& held = heldCascades[index];
    return cascadeOrigins[index] == CascadeOrigin {sun.direction, model.bounds}
           && cascadeStillFits(held, fitted)
           && cascadeViews[index].isFor(cascadeVolume(held, model, settings));
}

void ShadowRenderer::holdWind(Vector<ShadowCaster>& casters,
                              const ShadowSettings& settings)
{
    auto interval = settings.reuseMaps ? settings.windInterval : 1;
    auto blown = std::find_if(casters.begin(), casters.end(), isBlown);

    if (interval <= 1 || blown == casters.end())
    {
        heldWind.reset();
        return;
    }

    if (!heldWind.has_value() || heldWind->frames >= interval)
        heldWind = HeldWind {blown->wind};

    ++heldWind->frames;

    for (auto& caster: casters)
        if (isBlown(caster))
            caster.wind = heldWind->wind;
}

void ShadowRenderer::drawCascades(GPU::Frame& frame,
                                  const PunctualLight& sun,
                                  const GpuModel& model,
                                  Span<const ShadowCaster> casters,
                                  const SceneCamera& camera,
                                  float aspectRatio,
                                  const ShadowSettings& settings)
{
    auto fitting = CascadeSettings {};
    fitting.cascadeCount = std::clamp(settings.cascadeCount, 1, maxShadowCascades);
    fitting.mapSize = settings.directionalMapSize;
    fitting.maxDistance = settings.maxDistance;
    fitting.splitBlend = settings.splitBlend;
    fitting.firstPaddedCascade = firstFarCascade;
    fitting.padding = farCascadeInterval(settings) > 1 ? farCascadePadding : 0.f;

    if (auto margin = cascadeMargin(settings); margin > 0.f)
    {
        fitting.firstPaddedCascade = 0;
        fitting.padding = margin;
    }

    auto cascades = fitDirectionalCascades(
        camera, aspectRatio, sun.direction, paddedBounds(model.bounds), fitting);

    cascadeMaps.setSettings(cascadeMapSettings(settings, cascades.size()));

    auto held = Array<bool, maxShadowCascades> {};

    for (int i = 0; i < cascades.size(); ++i)
    {
        held[i] = holdsCascade(i, cascades[i], sun, model, settings);

        if (held[i] || keepsFit(i, cascades[i], sun, model, settings))
        {
            auto farDistance = cascades[i].farDistance;
            cascades[i] = heldCascades[i];
            cascades[i].farDistance = farDistance;
        }
        else
        {
            cascadeOrigins[i] = {sun.direction, model.bounds};
        }
    }

    heldCascades = cascades;
    heldSunDirection = sun.direction;
    cascadeMaps.setCascades(cascadeFitsOf(cascades, camera), camera);

    if (!cascadeMaps.getTarget().isValid())
    {
        dropSlots(frameDrawn.slots, ShadowKind::Directional);
        return;
    }

    for (int i = 0; i < cascades.size(); ++i)
    {
        if (held[i])
        {
            ++frameDrawn.counts.mapsReused;
            continue;
        }

        drawMap(
            cascadeViews[i],
            cascadeVolume(cascades[i], model, settings),
            [&] { return cascadeMaps.beginCasterPass(frame, i, shadowPassLabel); },
            model,
            casters,
            settings);
    }

    frameDrawn.cascades = cascades;
}

void ShadowRenderer::drawSpots(GPU::Frame& frame,
                               int spotCount,
                               const GpuModel& model,
                               Span<const ShadowCaster> casters,
                               const ShadowSettings& settings)
{
    spotMaps.setSettings({.size = settings.spotMapSize,
                          .numSpots = spotCount,
                          .depthBiasConstant = settings.depthBiasConstant,
                          .depthBiasSlope = settings.depthBiasSlope});

    if (!spotMaps.getTarget().isValid())
    {
        dropSlots(frameDrawn.slots, ShadowKind::Spot);
        return;
    }

    auto bounds = paddedBounds(model.bounds);

    for (int layer = 0; layer < spotCount; ++layer)
    {
        const auto* spot =
            lightWithSlot(model.lights, frameDrawn.slots, ShadowKind::Spot, layer);
        spotMaps.fitSpot(layer, *spot, localShadowRange(*spot, bounds));

        const auto& viewProjection = spotMaps.getSpot(layer).viewProjection;
        drawMap(
            spotViews[layer],
            localVolume(viewProjection, spotMaps.getGeneration(), model, settings),
            [&] { return spotMaps.beginCasterPass(frame, layer, shadowPassLabel); },
            model,
            casters,
            settings);
        frameDrawn.spotViewProjections.add(viewProjection);
    }
}

int ShadowRenderer::pointFacesDue(const PunctualLight& point,
                                  const ShadowDepthRange& range,
                                  const ShadowSettings& settings) const
{
    // A flame's light shakes by a few centimetres.
    constexpr auto farthestShake = 0.1f;

    auto stands = heldPoint.has_value()
                  && heldPoint->range.nearPlane == range.nearPlane
                  && heldPoint->range.farPlane == range.farPlane
                  && length(heldPoint->position - point.position) < farthestShake;

    return stands && settings.reuseMaps
               ? std::clamp(settings.pointFacesPerFrame, 1, cubeFaceCount)
               : cubeFaceCount;
}

void ShadowRenderer::drawPoint(GPU::Frame& frame,
                               const PunctualLight& point,
                               const GpuModel& model,
                               Span<const ShadowCaster> casters,
                               const ShadowSettings& settings)
{
    pointMap.setSettings({.size = settings.pointMapSize,
                          .depthBiasConstant = settings.depthBiasConstant,
                          .depthBiasSlope = settings.depthBiasSlope});

    if (!pointMap.getTarget().isValid())
    {
        dropSlots(frameDrawn.slots, ShadowKind::Point);
        return;
    }

    auto range = localShadowRange(point, paddedBounds(model.bounds));
    pointMap.fitAround(point.position, range);

    auto facesDue = pointFacesDue(point, range, settings);

    for (int turn = 0; turn < cubeFaceCount; ++turn)
    {
        auto face = (nextPointFace + turn) % cubeFaceCount;
        auto volume = localVolume(pointMap.getFaceViewProjection(face),
                                  pointMap.getGeneration(),
                                  model,
                                  settings);

        if (turn >= facesDue && pointViews[face].isForMapOf(volume))
        {
            ++frameDrawn.counts.mapsReused;
            continue;
        }

        drawMap(
            pointViews[face],
            volume,
            [&] { return pointMap.beginCasterPass(frame, face, shadowPassLabel); },
            model,
            casters,
            settings);
    }

    nextPointFace = (nextPointFace + facesDue) % cubeFaceCount;
    heldPoint = HeldPoint {point.position, range};

    frameDrawn.pointRange = range;
}

void ShadowRenderer::render(GPU::Frame& frame,
                            const GpuModel& model,
                            Span<const ShadowCaster> allCasters,
                            const SceneCamera& camera,
                            float aspectRatio,
                            const ShadowSettings& settings)
{
    frameDrawn = {};
    records.reset();
    ensureStandIns(&frame);
    ++framesDrawn;

    if (!frame.isValid() || !wasFrameValid)
        forgetMaps();

    wasFrameValid = frame.isValid();

    if (!settings.enabled || !model.isValid())
        return forgetMaps();

    frameDrawn.slots = assignShadowSlots(model.lights);
    auto& slots = frameDrawn.slots;

    const auto* sun = lightWithSlot(model.lights, slots, ShadowKind::Directional, 0);
    const auto* point = lightWithSlot(model.lights, slots, ShadowKind::Point, 0);

    // A light that went out leaves maps that age until it is back.
    if (sun == nullptr)
        heldCascades.clear();

    if (point == nullptr)
        heldPoint.reset();

    auto anyCaster = std::any_of(slots.begin(),
                                 slots.end(),
                                 [](const ShadowSlot& slot)
                                 { return slot.kind != ShadowKind::None; });

    if (!anyCaster)
    {
        slots.clear();
        heldWind.reset();
        return;
    }

    auto kept = Vector<ShadowCaster> {};

    for (const auto& caster: allCasters)
        if (castsShadow(caster))
            kept.add(caster);

    holdWind(kept, settings);

    auto casters = Span<const ShadowCaster>(kept.data(), kept.size());

    if (sun != nullptr)
        drawCascades(frame, *sun, model, casters, camera, aspectRatio, settings);

    auto spotCount = static_cast<int>(std::count_if(
        slots.begin(),
        slots.end(),
        [](const ShadowSlot& slot) { return slot.kind == ShadowKind::Spot; }));

    if (spotCount > 0)
        drawSpots(frame, spotCount, model, casters, settings);

    if (point != nullptr)
        drawPoint(frame, *point, model, casters, settings);

    if (frameDrawn.hasMaps())
        writeRecords(settings, camera, model.lights);
}

void ShadowRenderer::writeRecords(const ShadowSettings& settings,
                                  const SceneCamera& camera,
                                  const Vector<PunctualLight>& lights)
{
    namespace R = ShadowRecords;

    auto recordCount = static_cast<int>(R::lightSlots) + std::max(lights.size(), 1);
    auto data = Vector<float> {};
    data.resize(recordCount * recordWidth, 0.f);

    const auto& cascades = frameDrawn.cascades;

    putRecord(data,
              R::header,
              {static_cast<float>(cascades.size()),
               settings.normalOffset,
               filterRadiusInUv(settings, settings.directionalMapSize),
               filterRadiusInUv(settings, settings.spotMapSize)});

    auto forward = camera.forward();
    putRecord(data, R::cameraForward, {forward.x, forward.y, forward.z, 0.f});

    auto ends = Vec4 {R::unusedCascadeDistance,
                      R::unusedCascadeDistance,
                      R::unusedCascadeDistance,
                      R::unusedCascadeDistance};
    auto texels = Vec4 {};

    for (int i = 0; i < std::min(cascades.size(), maxShadowCascades); ++i)
    {
        ends[i] = cascades[i].farDistance;
        texels[i] = cascades[i].texelWorldSize;
        putMatrix(data,
                  R::cascadeMatrices + 4u * static_cast<unsigned>(i),
                  cascades[i].viewProjection);
    }

    putRecord(data, R::cascadeFarDistances, ends);
    putRecord(data, R::cascadeTexelSizes, texels);

    auto spotFactors = Vec4 {};

    for (int layer = 0; layer < frameDrawn.spotViewProjections.size(); ++layer)
    {
        const auto& spot = spotMaps.getSpot(layer);
        putMatrix(data,
                  R::spotMatrices + 4u * static_cast<unsigned>(layer),
                  spot.viewProjection);
        spotFactors[layer] = spot.texelWorldSizePerDistance;

        const auto* light =
            lightWithSlot(lights, frameDrawn.slots, ShadowKind::Spot, layer);
        auto size = light != nullptr ? light->size : 0.f;
        putRecord(data,
                  R::spotSoftShadows + static_cast<unsigned>(layer),
                  {spot.range.nearPlane, spot.range.farPlane, size, 0.f});
    }

    putRecord(data, R::spotTexelFactors, spotFactors);

    if (frameDrawn.pointRange.has_value())
    {
        auto pointSize = static_cast<float>(std::max(settings.pointMapSize, 1));
        putRecord(data,
                  R::pointParameters,
                  {frameDrawn.pointRange->nearPlane,
                   frameDrawn.pointRange->farPlane,
                   2.f / pointSize,
                   settings.filterStep});
    }

    for (int i = 0; i < frameDrawn.slots.size(); ++i)
        putRecord(data,
                  R::lightSlots + static_cast<unsigned>(i),
                  {slotKind(frameDrawn.slots[i].kind),
                   static_cast<float>(frameDrawn.slots[i].layer),
                   0.f,
                   0.f});

    if (!recordBuffers)
        recordBuffers = makeOwned<GPU::StreamingBuffers>(GPU::BufferUsage::Storage);

    auto bytes = static_cast<std::int64_t>(data.size()) * sizeof(float);
    records = recordBuffers->write(data.data(), bytes);
}

Blocks::CascadedShadowMap* ShadowRenderer::drawnCascades()
{
    return hasMaps() && !frameDrawn.cascades.empty() ? &cascadeMaps : nullptr;
}

Blocks::SpotShadowMaps* ShadowRenderer::drawnSpots()
{
    return hasMaps() && !frameDrawn.spotViewProjections.empty() ? &spotMaps
                                                                : nullptr;
}

Vector<ShadowRenderer::Precompilation> ShadowRenderer::describePrecompilation() const
{
    auto described = Vector<Precompilation> {};

    for (const auto& entry: casterShaders)
        described.add({.features = entry.key.features,
                       .precompiled = entry.shader->isPrecompiled(
                           entry.key.features.overrides())});

    return described;
}

void ShadowRenderer::bind(PbrShader& shader, const GpuModel& model)
{
    ensureStandIns(nullptr);

    auto drawn = hasMaps();

    shader.cascadeShadowMaps = drawn && !frameDrawn.cascades.empty()
                                   ? cascadeMaps.getTarget()
                                   : *standInArray;
    shader.spotShadowMaps = drawn && !frameDrawn.spotViewProjections.empty()
                                ? spotMaps.getTarget()
                                : *standInArray;
    shader.pointShadowMap = drawn && frameDrawn.pointRange.has_value()
                                ? pointMap.getTarget()
                                : *standInCube;

    if (drawn)
        shader.shadowData = *records;
    else
        shader.shadowData = *model.fallbackStorageBuffer;
}
} // namespace EACPModels::Render
