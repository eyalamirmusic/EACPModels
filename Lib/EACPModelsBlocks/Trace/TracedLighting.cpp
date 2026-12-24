#include "TracedLighting.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto traceRayBytes = static_cast<std::int64_t>(sizeof(TraceRay));
constexpr auto traceRecordBytes = static_cast<std::int64_t>(sizeof(Vec4));

GPU::Buffer recordStorageOf(const Vector<Vec4>& records)
{
    return GPU::Device::shared().makeBuffer(records, GPU::BufferUsage::Storage);
}

GPU::Texture makeWhiteCube()
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = 1;
    descriptor.height = 1;
    descriptor.format = GPU::TextureFormat::RGBA8Unorm;
    descriptor.cube = true;
    auto pixels = Array<std::uint8_t, 24> {};
    pixels.fill(255);
    return GPU::Device::shared().makeTexture(descriptor, pixels.data());
}

int atLeastOne(int value)
{
    return std::max(value, 1);
}

int denoiserIterationsAt(const RayTracingTier& tier, float gridScale)
{
    auto iterations = std::max(tier.denoiserIterations, 0);

    if (!tier.fewerPassesOnCoarserGrids || iterations <= 1)
        return iterations;

    auto halvings = std::lround(-std::log2(std::clamp(gridScale, 0.05f, 1.f)));
    return std::max(iterations - static_cast<int>(halvings), 1);
}

TraceDenoiserSettings denoiserFor(const TracedLightingSettings& settings)
{
    auto denoiser = settings.denoiser;
    denoiser.iterations = std::max(settings.tier.denoiserIterations, 0);
    return denoiser;
}

TraceDenoiserSettings visibilityDenoiserFor(const TracedLightingSettings& settings)
{
    auto denoiser = denoiserFor(settings);
    denoiser.suppressFireflies = false;
    denoiser.leavesFlat = true;
    return denoiser;
}

TraceDenoiserSettings occlusionDenoiserFor(const TracedLightingSettings& settings)
{
    auto denoiser = visibilityDenoiserFor(settings);
    denoiser.iterations =
        denoiserIterationsAt(settings.tier, settings.tier.softLightingScale);
    return denoiser;
}

TraceDenoiserSettings bouncedDenoiserFor(const TracedLightingSettings& settings)
{
    auto denoiser = denoiserFor(settings);
    denoiser.suppressFireflies = false;
    denoiser.iterations =
        denoiserIterationsAt(settings.tier, settings.tier.softLightingScale) + 1;
    return denoiser;
}

// Far past the frames a history remembers, so no repeat draws the same rays as
// a frame that joins it later.
constexpr auto firstRepeatedNoiseFrame = 1 << 24;

int visibilityRepeatsAfterCut(const RayTracingTier& tier,
                              const TraceDenoiserSettings& denoiser,
                              int samplesPerFrame)
{
    if (!denoiser.temporal)
        return 0;

    auto longest = std::max(static_cast<int>(denoiser.maxHistory), 1);
    auto frames =
        (tier.visibilityRaysAfterCut + samplesPerFrame - 1) / samplesPerFrame;
    return std::clamp(frames, 1, longest) - 1;
}

float brightestBouncedRay(const TracedLightingSettings& settings)
{
    constexpr auto unlimited = 1e30f;
    return settings.globalIlluminationClamp > 0.f ? settings.globalIlluminationClamp
                                                  : unlimited;
}

TracedLightingSettings overlaySettingsFor(const TracedLightingSettings& settings)
{
    auto overlaySettings = settings;
    overlaySettings.shadows = false;
    overlaySettings.occlusion = false;
    overlaySettings.globalIllumination = false;
    overlaySettings.tier.denoiserIterations =
        denoiserIterationsAt(settings.tier, settings.tier.overlayScale);
    return overlaySettings;
}

template <typename SurfaceKernel>
void setSurfaceInputs(SurfaceKernel& kernel,
                      const TraceCamera& camera,
                      const GPU::Texture& surfaceImage,
                      const GPU::Texture& motionImage,
                      const GPU::Buffer& surfaces)
{
    kernel.camera.set(camera);
    kernel.surfaceImage = surfaceImage;
    kernel.motionImage = motionImage;
    kernel.surfaces = surfaces;
    kernel.fullSize = Vec4 {static_cast<float>(surfaceImage.width()),
                            static_cast<float>(surfaceImage.height()),
                            0.f,
                            0.f};
}
} // namespace

struct TracedLighting::Kernels
{
    GBufferSurfaceKernel surface;
    GBufferOverlaySurfaceKernel overlaySurface;
    ReflectionRayKernel reflectionRays;
    ShadowRayKernel shadowRays;
    OcclusionRayKernel occlusionRays;
    ReflectionShadingKernel shading;
    RadianceResolveKernel radianceResolve;
    VisibilityResolveKernel shadowResolve;
    VisibilityResolveKernel occlusionResolve;
    TracedLightingComposeKernel compose;

    // Made when a tier first traces soft lighting on a coarser grid.
    OwningPointer<TraceUpsampleKernel> upsample;

    struct GlobalIllumination
    {
        GlobalIlluminationRayKernel rays;
        GlobalIlluminationShadingKernel shading;
        GlobalIlluminationResolveKernel resolve;
    };

    // Made when global illumination is first asked for.
    OwningPointer<GlobalIllumination> bounced;

    static bool prepareAll(Span<GPU::ComputeProgram* const> kernels)
    {
        auto valid = true;

        for (auto* kernel: kernels)
        {
            if (!kernel->isValid())
                kernel->prepare();

            valid = valid && kernel->isValid();
        }

        return valid;
    }

    bool prepareGlobalIllumination()
    {
        if (!bounced)
            bounced = makeOwned<GlobalIllumination>();

        auto all = Array<GPU::ComputeProgram*, 3> {
            &bounced->rays, &bounced->shading, &bounced->resolve};
        return prepareAll(all);
    }

    bool prepareUpsample()
    {
        if (!upsample)
            upsample = makeOwned<TraceUpsampleKernel>();

        auto all = Array<GPU::ComputeProgram*, 1> {upsample.get()};
        return prepareAll(all);
    }

    bool prepare(const TracedLightingSettings& settings)
    {
        auto all = Array<GPU::ComputeProgram*, 10> {&surface,
                                                    &overlaySurface,
                                                    &reflectionRays,
                                                    &shadowRays,
                                                    &occlusionRays,
                                                    &shading,
                                                    &radianceResolve,
                                                    &shadowResolve,
                                                    &occlusionResolve,
                                                    &compose};
        return prepareAll(all)
               && (!settings.globalIllumination || prepareGlobalIllumination());
    }
};

void TracedLighting::Layer::reset()
{
    reflectionFilter.reset();
    shadowFilter.reset();
    occlusionFilter.reset();
    bouncedFilter.reset();
    frameCount = 0;
}

TracedLightingSettings
    tracedSettingsWithinTier(const TracedLightingSettings& settings)
{
    auto allowed = settings;
    allowed.occlusion = settings.occlusion && settings.tier.occlusion;
    allowed.globalIllumination =
        settings.globalIllumination && settings.tier.globalIllumination;
    return allowed;
}

std::int64_t TracedLightingBufferBytes::scratch() const
{
    return rays + hits + visibility + radiance + lightRays;
}

std::int64_t TracedLightingBufferBytes::layer() const
{
    return surfaces + reflectionSignal + shadowSignal + occlusionSignal
           + bouncedSignal + traced + denoisers + softSurfaces + softOcclusionSignal
           + softBouncedSignal;
}

TracedLightingBufferBytes
    tracedLightingBufferBytes(const TraceGridSize& grid,
                              const TracedLightingSettings& settings)
{
    auto bytes = TracedLightingBufferBytes {};
    auto pixels = static_cast<std::int64_t>(grid.pixels());

    if (pixels <= 0 || !settings.anyEnabled())
        return bytes;

    auto buffer = [](bool needed, std::int64_t size)
    { return needed ? std::max(size, traceRecordBytes) : std::int64_t {0}; };
    auto denoiser = [](bool on, const TraceGridSize& size)
    {
        return on ? traceDenoiserBytes(
                        size.width, size.height, TraceDenoiserOutput::Buffer)
                  : 0;
    };

    const auto& tier = settings.tier;
    auto softGrid = softLightingGrid(grid, tier);
    auto softPixels = static_cast<std::int64_t>(softGrid.pixels());
    auto reflectionRays =
        settings.reflections ? pixels * atLeastOne(tier.reflectionRaysPerPixel) : 0;
    auto shadowRays = settings.shadows ? pixels * maxTracedShadowLights
                                             * atLeastOne(tier.shadowRaysPerPixel)
                                       : 0;
    auto occlusionRays =
        settings.occlusion ? softPixels * atLeastOne(tier.occlusionRaysPerPixel) : 0;
    auto bouncedRays =
        settings.globalIllumination
            ? softPixels * atLeastOne(tier.globalIlluminationRaysPerPixel)
            : 0;
    auto mostShadedRays = std::max(reflectionRays, bouncedRays);
    auto mostVisibilityRays = std::max({shadowRays, occlusionRays, bouncedRays});
    auto mostRays = std::max(mostShadedRays, mostVisibilityRays);
    auto radianceRecords = std::max(
        reflectionRays, bouncedRays * globalIlluminationRadianceRecordCount);

    bytes.rays = buffer(true, mostRays * traceRayBytes);
    bytes.hits = buffer(
        mostShadedRays > 0,
        traceResultBytes(TraceQuery::ClosestHit, static_cast<int>(mostShadedRays)));
    bytes.visibility = buffer(
        mostVisibilityRays > 0,
        traceResultBytes(TraceQuery::AnyHit, static_cast<int>(mostVisibilityRays)));
    bytes.radiance = buffer(mostShadedRays > 0, radianceRecords * traceRecordBytes);
    bytes.lightRays =
        buffer(settings.globalIllumination, bouncedRays * traceRayBytes);

    bytes.surfaces =
        buffer(true, pixels * traceSurfaceRecordCount * traceRecordBytes);
    bytes.reflectionSignal = buffer(settings.reflections, pixels * traceRecordBytes);
    bytes.shadowSignal = buffer(settings.shadows, pixels * traceRecordBytes);
    bytes.occlusionSignal = buffer(settings.occlusion, pixels * traceRecordBytes);
    bytes.bouncedSignal =
        buffer(settings.globalIllumination, pixels * traceRecordBytes);
    bytes.traced =
        buffer(true, pixels * tracedLightingRecordCount * traceRecordBytes);
    bytes.denoisers = denoiser(settings.reflections, grid)
                      + denoiser(settings.shadows, grid)
                      + denoiser(settings.occlusion, softGrid)
                      + denoiser(settings.globalIllumination, softGrid);

    if (softGrid != grid)
    {
        auto anySoft = settings.occlusion || settings.globalIllumination;
        bytes.softSurfaces =
            buffer(anySoft, softPixels * traceSurfaceRecordCount * traceRecordBytes);
        bytes.softOcclusionSignal =
            buffer(settings.occlusion, softPixels * traceRecordBytes);
        bytes.softBouncedSignal =
            buffer(settings.globalIllumination, softPixels * traceRecordBytes);
    }

    return bytes;
}

std::int64_t tracedLightingBytes(const TraceGridSize& grid,
                                 const TracedLightingSettings& settings)
{
    auto allowed = tracedSettingsWithinTier(settings);
    auto opaque = tracedLightingBufferBytes(grid, allowed);
    auto overlay = tracedLightingBufferBytes(overlayGrid(grid, settings.tier),
                                             overlaySettingsFor(allowed));

    auto scratch = std::max(opaque.rays, overlay.rays)
                   + std::max(opaque.hits, overlay.hits)
                   + std::max(opaque.visibility, overlay.visibility)
                   + std::max(opaque.radiance, overlay.radiance)
                   + std::max(opaque.lightRays, overlay.lightRays);
    return scratch + opaque.layer() + overlay.layer();
}

TraceGridSize
    tracedLightingGrid(int width, int height, const TracedLightingSettings& settings)
{
    const auto& tier = settings.tier;
    auto grid = fitTraceGrid(traceGridSize(width, height, tier), tier);

    if (tier.memoryBudgetBytes <= 0)
        return grid;

    auto bytesOf = [&](const TraceGridSize& size)
    { return tracedLightingBytes(size, settings); };
    auto fitted = shrinkTraceGrid(grid, bytesOf, tier.memoryBudgetBytes);

    auto shrunkTooFar =
        fitted != grid && fitted.pixels() < minimumBudgetedTracePixels;

    if (shrunkTooFar || bytesOf(fitted) > tier.memoryBudgetBytes)
        return {};

    return fitted;
}

TracedLighting::TracedLighting() = default;
TracedLighting::~TracedLighting() = default;
TracedLighting::TracedLighting(TracedLighting&&) noexcept = default;
TracedLighting& TracedLighting::operator=(TracedLighting&&) noexcept = default;

bool TracedLighting::setScene(const TraceScene& scene,
                              Span<const TraceMaterial> materialsToUse)
{
    if (!GPU::Device::shared().isValid())
        return false;

    if (!tracer)
        tracer = makeTracer();

    if (!tracer)
        return false;

    sceneSet = tracer->setScene(scene);
    auto records = traceMaterialRecords(materialsToUse);
    boundMaterials = nullptr;
    materials.clear();
    materials.add(records.data(), records.size());
    materialCount = atLeastOne(static_cast<int>(materialsToUse.size()));
    currentMaterials.clear();
    currentMaterials.addFrom(materialsToUse);
    resetHistory();
    return sceneSet;
}

void TracedLighting::updateMaterials(Span<const TraceMaterial> updated)
{
    if (!sceneSet || static_cast<int>(updated.size()) != currentMaterials.size())
        return;

    for (int i = 0; i < currentMaterials.size(); ++i)
    {
        if (updated[i] == currentMaterials[i])
            continue;

        currentMaterials[i] = updated[i];
        auto records = traceMaterialRecords({&currentMaterials[i], 1});
        materials.write(
            i * traceMaterialRecordCount, records.data(), records.size());
    }
}

bool TracedLighting::updateInstances(Span<const TraceInstance> instances)
{
    return sceneSet && tracer->updateInstances(instances);
}

bool TracedLighting::hasScene() const
{
    return sceneSet;
}

void TracedLighting::setLights(Span<const PunctualLight> lightsToUse)
{
    if (!GPU::Device::shared().isValid())
        return;

    lights = recordStorageOf(traceLightRecords(lightsToUse));
    lightCount = static_cast<int>(lightsToUse.size());
    shadowChannels = chooseTracedShadowLights(lightsToUse);
}

void TracedLighting::setEnvironment(const TraceEnvironment& environmentToUse)
{
    environment = environmentToUse;
}

void TracedLighting::sizedBuffer(std::optional<GPU::Buffer>& buffer,
                                 std::int64_t bytes)
{
    if (bytes <= 0)
        return;

    if (!buffer.has_value() || !buffer->isValid() || buffer->size() < bytes)
        buffer = GPU::Device::shared().makeBuffer(bytes, GPU::BufferUsage::Storage);
}

void TracedLighting::reportBudgetedGrid(const TraceGridSize& size,
                                        const TracedLightingSettings& settings)
{
    auto budget = settings.tier.memoryBudgetBytes;

    if (budget <= 0)
        return;

    constexpr auto megabyte = 1024.0 * 1024.0;
    auto bytes = static_cast<double>(tracedLightingBytes(size, settings));
    eacp::Console::print(eacp::Strings::format(
        "Traced lighting: {}x{} grid, about {:.1f} MB of a {:.0f} MB "
        "budget",
        size.width,
        size.height,
        bytes / megabyte,
        static_cast<double>(budget) / megabyte));
}

std::int64_t TracedLighting::gridBufferBytes() const
{
    auto bytesOf = [](const std::optional<GPU::Buffer>& buffer)
    { return buffer.has_value() ? buffer->size() : std::int64_t {0}; };
    auto layerBytes = [&](const Layer& layer)
    {
        return bytesOf(layer.surfaces) + bytesOf(layer.reflectionSignal)
               + bytesOf(layer.shadowSignal) + bytesOf(layer.occlusionSignal)
               + bytesOf(layer.bouncedSignal) + bytesOf(layer.traced)
               + bytesOf(layer.softSurfaces) + bytesOf(layer.softOcclusionSignal)
               + bytesOf(layer.softBouncedSignal)
               + layer.reflectionFilter.allocatedBytes()
               + layer.shadowFilter.allocatedBytes()
               + layer.occlusionFilter.allocatedBytes()
               + layer.bouncedFilter.allocatedBytes();
    };

    return bytesOf(rays) + bytesOf(hits) + bytesOf(visibility) + bytesOf(radiance)
           + bytesOf(lightRays) + layerBytes(opaque) + layerBytes(overlay);
}

bool TracedLighting::canTrace(const TracedLightingSettings& settings) const
{
    return settings.anyEnabled() && sceneSet && GPU::Device::shared().isValid();
}

bool TracedLighting::prepare(Layer& layer,
                             const TraceGridSize& size,
                             const TracedLightingSettings& settings)
{
    if (size.pixels() <= 0)
        return false;

    if (!kernels)
        kernels = makeOwned<Kernels>();

    if (!kernels->prepare(settings))
        return false;

    if (!fallbackCube.has_value())
        fallbackCube = makeWhiteCube();

    if (!lights.has_value())
        setLights({});

    auto bytes = tracedLightingBufferBytes(size, settings);
    sizedBuffer(rays, bytes.rays);
    sizedBuffer(hits, bytes.hits);
    sizedBuffer(visibility, bytes.visibility);
    sizedBuffer(radiance, bytes.radiance);
    sizedBuffer(lightRays, bytes.lightRays);

    sizedBuffer(layer.surfaces, bytes.surfaces);
    sizedBuffer(layer.reflectionSignal, bytes.reflectionSignal);
    sizedBuffer(layer.shadowSignal, bytes.shadowSignal);
    sizedBuffer(layer.occlusionSignal, bytes.occlusionSignal);
    sizedBuffer(layer.bouncedSignal, bytes.bouncedSignal);
    sizedBuffer(layer.traced, bytes.traced);
    sizedBuffer(layer.softSurfaces, bytes.softSurfaces);
    sizedBuffer(layer.softOcclusionSignal, bytes.softOcclusionSignal);
    sizedBuffer(layer.softBouncedSignal, bytes.softBouncedSignal);

    auto softGrid = softLightingGrid(size, settings.tier);
    auto resized = [](bool on, TraceDenoiser& filter, const TraceGridSize& to)
    {
        return !on
               || filter.resize(to.width, to.height, TraceDenoiserOutput::Buffer);
    };

    auto denoisersReady =
        resized(settings.reflections, layer.reflectionFilter, size)
        && resized(settings.shadows, layer.shadowFilter, size)
        && resized(settings.occlusion, layer.occlusionFilter, softGrid)
        && resized(settings.globalIllumination, layer.bouncedFilter, softGrid)
        && (softGrid == size || kernels->prepareUpsample());

    boundMaterials = materials.sync();

    if (!denoisersReady || !lights.has_value() || boundMaterials == nullptr
        || !fallbackCube->isValid())
        return false;

    layer.grid = size;
    layer.softGrid = softGrid;
    return true;
}

bool TracedLighting::render(GPU::Frame& frame,
                            const GBufferTargets& gBuffer,
                            const TraceCamera& camera,
                            const TracedLightingSettings& settings)
{
    const auto* surface = gBuffer.getSurface();
    const auto* motion = gBuffer.getMotion();

    if (surface == nullptr || motion == nullptr)
    {
        opaque.hasResult = false;
        return false;
    }

    return render(frame, *surface, *motion, camera, settings);
}

bool TracedLighting::render(GPU::Frame& frame,
                            const GPU::Texture& surfaceImage,
                            const GPU::Texture& motionImage,
                            const TraceCamera& camera,
                            const TracedLightingSettings& requested)
{
    opaque.hasResult = false;
    auto settings = tracedSettingsWithinTier(requested);
    auto grid =
        tracedLightingGrid(surfaceImage.width(), surfaceImage.height(), settings);
    auto gridChanged = grid != opaque.grid;

    if (!canTrace(settings) || !prepare(opaque, grid, settings))
        return false;

    if (gridChanged)
        reportBudgetedGrid(grid, settings);

    tracer->prepare(frame);

    auto& kernel = kernels->surface;
    setSurfaceInputs(kernel, camera, surfaceImage, motionImage, *opaque.surfaces);
    frame.beginCompute("Traced surfaces")
        .dispatch(kernel, opaque.grid.width, opaque.grid.height);

    auto tracesSoftLighting = settings.occlusion || settings.globalIllumination;

    if (tracesSoftLighting && opaque.upsamplesSoftLighting())
    {
        kernel.surfaces = *opaque.softSurfaces;
        frame.beginCompute("Traced soft lighting surfaces")
            .dispatch(kernel, opaque.softGrid.width, opaque.softGrid.height);
    }

    traceLayer(frame, opaque, "Traced", motionImage, camera, settings);
    return true;
}

bool TracedLighting::renderOverlay(GPU::Frame& frame,
                                   const GPU::Texture& frontSurface,
                                   const GPU::Texture& frontMotion,
                                   const GPU::Texture& behindMotion,
                                   const TraceCamera& camera,
                                   const TracedLightingSettings& settings)
{
    overlay.hasResult = false;
    auto allowed = tracedSettingsWithinTier(settings);
    auto overlaySettings = overlaySettingsFor(allowed);
    auto grid = overlayGrid(
        tracedLightingGrid(frontSurface.width(), frontSurface.height(), allowed),
        allowed.tier);

    if (!canTrace(overlaySettings) || !prepare(overlay, grid, overlaySettings))
        return false;

    tracer->prepare(frame);

    auto& kernel = kernels->overlaySurface;
    setSurfaceInputs(kernel, camera, frontSurface, frontMotion, *overlay.surfaces);
    kernel.behindMotionImage = behindMotion;
    frame.beginCompute("Overlay surfaces")
        .dispatch(kernel, overlay.grid.width, overlay.grid.height);

    traceLayer(frame, overlay, "Overlay", frontMotion, camera, overlaySettings);
    return true;
}

void TracedLighting::traceLayer(GPU::Frame& frame,
                                Layer& layer,
                                std::string_view name,
                                const GPU::Texture& motionImage,
                                const TraceCamera& camera,
                                const TracedLightingSettings& settings)
{
    const auto& tier = settings.tier;
    auto& k = *kernels;
    const auto& size = layer.grid;
    auto pixels = size.pixels();
    auto& layerSurfaces = *layer.surfaces;
    auto beginStage = [&](std::string_view stage)
    { return frame.beginCompute(eacp::Strings::format("{} {}", name, stage)); };

    if (settings.reflections)
    {
        auto pass = beginStage("reflection rays");
        auto samples = atLeastOne(tier.reflectionRaysPerPixel);
        k.reflectionRays.common.set(layerSurfaces,
                                    *rays,
                                    samples,
                                    layer.frameCount,
                                    settings.rayBias,
                                    settings.rayBiasPerDepth);
        k.reflectionRays.eye = Vec4 {camera.eye.x, camera.eye.y, camera.eye.z, 0.f};
        k.reflectionRays.parameters = Vec4 {
            tier.reflectionRoughnessCutoff, settings.mirrorRoughness, 0.f, 0.f};
        pass.dispatch(k.reflectionRays, size.width * samples, size.height);

        tracer->trace(
            pass, TraceQuery::ClosestHit, {&*rays, pixels * samples}, *hits);
        pass.end();
        auto shadingPass = beginStage("hit shading");

        auto surroundings = boundEnvironment();
        k.shading.rays = *rays;
        k.shading.hits = *hits;
        k.shading.surfaces = layerSurfaces;
        k.shading.materials = *boundMaterials;
        k.shading.lights = *lights;
        k.shading.radiance = *radiance;
        k.shading.environment = surroundings.cube;
        k.shading.environmentTint = surroundings.tintAndMaxLevel;
        k.shading.counts = Vec4 {static_cast<float>(samples),
                                 static_cast<float>(lightCount),
                                 static_cast<float>(materialCount),
                                 0.f};
        shadingPass.dispatch(k.shading, size.width * samples, size.height);

        k.radianceResolve.radiance = *radiance;
        k.radianceResolve.signal = *layer.reflectionSignal;
        k.radianceResolve.samples = static_cast<std::uint32_t>(samples);
        shadingPass.dispatch(k.radianceResolve, size.width, size.height);
        shadingPass.end();

        auto denoisePass = beginStage("reflection denoise");
        layer.reflectionFilter.denoise(denoisePass,
                                       *layer.reflectionSignal,
                                       layerSurfaces,
                                       2,
                                       denoiserFor(settings),
                                       &motionImage);
    }

    auto traceVisibility = [&](std::string_view effect,
                               GPU::ComputeProgram& rayKernel,
                               SurfaceRayUniforms& common,
                               VisibilityResolveKernel& resolve,
                               const TraceTarget& target,
                               TraceDenoiser& filter,
                               const TraceDenoiserSettings& denoiser,
                               int lanes,
                               int samples)
    {
        const auto& grid = target.grid;

        auto traceSignal = [&](GPU::ComputePass& pass, int noiseFrame)
        {
            common.set(target.surfaces,
                       *rays,
                       samples,
                       noiseFrame,
                       settings.rayBias,
                       settings.rayBiasPerDepth);
            pass.dispatch(rayKernel, grid.width * lanes * samples, grid.height);

            tracer->trace(pass,
                          TraceQuery::AnyHit,
                          {&*rays, grid.pixels() * lanes * samples},
                          *visibility,
                          TraceOptions {.mask = tracedOccluderMask});

            resolve.visibility = *visibility;
            resolve.surfaces = target.surfaces;
            resolve.signal = target.signal;
            resolve.samples = static_cast<std::uint32_t>(samples);
            resolve.lanes = static_cast<std::uint32_t>(lanes);
            pass.dispatch(resolve, grid.width, grid.height);
        };

        auto repeats = filter.hasHistory()
                           ? 0
                           : visibilityRepeatsAfterCut(tier, denoiser, samples);

        if (repeats > 0)
        {
            auto pass = beginStage(eacp::Strings::format("{} after a cut", effect));

            for (int i = 0; i < repeats; ++i)
            {
                traceSignal(pass, firstRepeatedNoiseFrame + i);
                filter.accumulate(pass, target.signal, target.surfaces, 2, denoiser);
            }
        }

        auto pass = beginStage(eacp::Strings::format("{} rays", effect));
        traceSignal(pass, layer.frameCount);
        pass.end();

        // What the repeats gathered is this frame's own: it has not moved.
        const auto* motion = repeats > 0 ? nullptr : &motionImage;
        auto denoisePass = beginStage(eacp::Strings::format("{} denoise", effect));
        filter.denoise(
            denoisePass, target.signal, target.surfaces, 2, denoiser, motion);
    };

    auto softTarget = [&](std::optional<GPU::Buffer>& signal,
                          std::optional<GPU::Buffer>& softSignal) -> TraceTarget
    {
        if (layer.upsamplesSoftLighting())
            return {layer.softGrid, *layer.softSurfaces, *softSignal};

        return {size, layerSurfaces, *signal};
    };

    if (settings.shadows)
    {
        // Channels fill from the first, so the lanes left out hold no light.
        auto lanes = atLeastOne(static_cast<int>(
            std::ranges::count_if(shadowChannels, [](int i) { return i >= 0; })));
        k.shadowResolve.restIsLit = 1u;
        k.shadowRays.lights = *lights;
        k.shadowRays.lightIndices = Vec4 {static_cast<float>(shadowChannels[0]),
                                          static_cast<float>(shadowChannels[1]),
                                          static_cast<float>(shadowChannels[2]),
                                          static_cast<float>(lanes)};
        traceVisibility("shadow",
                        k.shadowRays,
                        k.shadowRays.common,
                        k.shadowResolve,
                        {size, layerSurfaces, *layer.shadowSignal},
                        layer.shadowFilter,
                        visibilityDenoiserFor(settings),
                        lanes,
                        atLeastOne(tier.shadowRaysPerPixel));
    }

    if (settings.occlusion)
    {
        k.occlusionRays.parameters = Vec4 {settings.occlusionRadius, 0.f, 0.f, 0.f};
        traceVisibility("occlusion",
                        k.occlusionRays,
                        k.occlusionRays.common,
                        k.occlusionResolve,
                        softTarget(layer.occlusionSignal, layer.softOcclusionSignal),
                        layer.occlusionFilter,
                        occlusionDenoiserFor(settings),
                        1,
                        atLeastOne(tier.occlusionRaysPerPixel));
    }

    if (settings.globalIllumination)
    {
        auto pass = beginStage("bounced light rays");
        auto target = softTarget(layer.bouncedSignal, layer.softBouncedSignal);
        traceGlobalIllumination(pass, layer, target, settings);
        pass.end();

        auto denoisePass = beginStage("bounced light denoise");
        layer.bouncedFilter.denoise(denoisePass,
                                    target.signal,
                                    target.surfaces,
                                    2,
                                    bouncedDenoiserFor(settings),
                                    &motionImage);
    }

    auto composePass = beginStage("compose");

    auto resultOr = [&](bool on, const TraceDenoiser& filter) -> const GPU::Buffer&
    {
        const auto* result = on ? filter.resultBuffer() : nullptr;
        return result != nullptr ? *result : layerSurfaces;
    };

    auto softResultOr = [&](bool on,
                            const TraceDenoiser& filter,
                            std::optional<GPU::Buffer>& signal,
                            const Vec4& nothingNear) -> const GPU::Buffer&
    {
        if (on && layer.upsamplesSoftLighting() && filter.resultBuffer() != nullptr)
            return upsampledSoftSignal(
                composePass, layer, filter, *signal, nothingNear);

        return resultOr(on, filter);
    };

    const auto& occluded = softResultOr(settings.occlusion,
                                        layer.occlusionFilter,
                                        layer.occlusionSignal,
                                        {1.f, 1.f, 1.f, 1.f});
    const auto& bounced = softResultOr(settings.globalIllumination,
                                       layer.bouncedFilter,
                                       layer.bouncedSignal,
                                       {0.f, 0.f, 0.f, 1.f});

    k.compose.surfaces = layerSurfaces;
    k.compose.reflections = resultOr(settings.reflections, layer.reflectionFilter);
    k.compose.shadows = resultOr(settings.shadows, layer.shadowFilter);
    k.compose.occlusion = occluded;
    k.compose.bounced = bounced;
    k.compose.bouncedOn = settings.globalIllumination ? 1.f : 0.f;
    k.compose.traced = *layer.traced;
    k.compose.effects = Vec4 {settings.reflections ? 1.f : 0.f,
                              settings.shadows ? 1.f : 0.f,
                              settings.occlusion ? 1.f : 0.f,
                              tier.reflectionRoughnessCutoff};
    composePass.dispatch(k.compose, size.width, size.height);

    ++layer.frameCount;
    layer.hasResult = true;
}

const GPU::Buffer& TracedLighting::upsampledSoftSignal(GPU::ComputePass& pass,
                                                       Layer& layer,
                                                       const TraceDenoiser& filter,
                                                       GPU::Buffer& signal,
                                                       const Vec4& nothingNear)
{
    auto& kernel = *kernels->upsample;
    kernel.coarseSignal = *filter.resultBuffer();
    kernel.coarseSurfaces = *layer.softSurfaces;
    kernel.surfaces = *layer.surfaces;
    kernel.signal = signal;
    kernel.coarseSize = Vec4 {static_cast<float>(layer.softGrid.width),
                              static_cast<float>(layer.softGrid.height),
                              0.f,
                              0.f};
    kernel.nothingNear = nothingNear;
    pass.dispatch(kernel, layer.grid.width, layer.grid.height);
    return signal;
}

TracedLighting::BoundEnvironment TracedLighting::boundEnvironment() const
{
    auto hasCube = environment.cube != nullptr && environment.cube->isValid();
    const auto& tint = environment.tint;
    return {hasCube ? *environment.cube : *fallbackCube,
            {tint.x, tint.y, tint.z, hasCube ? environment.maxLevel : 0.f}};
}

void TracedLighting::traceGlobalIllumination(GPU::ComputePass& pass,
                                             const Layer& layer,
                                             const TraceTarget& target,
                                             const TracedLightingSettings& settings)
{
    auto& k = *kernels->bounced;
    const auto& size = target.grid;
    auto samples = atLeastOne(settings.tier.globalIlluminationRaysPerPixel);
    auto rayCount = size.pixels() * samples;
    // Light passes the glass that shadow rays pass.
    auto occludersOnly = TraceOptions {.mask = tracedOccluderMask};

    k.rays.common.set(target.surfaces,
                      *rays,
                      samples,
                      layer.frameCount,
                      settings.rayBias,
                      settings.rayBiasPerDepth);
    k.rays.parameters = Vec4 {settings.globalIlluminationReach, 0.f, 0.f, 0.f};
    pass.dispatch(k.rays, size.width * samples, size.height);
    tracer->trace(
        pass, TraceQuery::ClosestHit, {&*rays, rayCount}, *hits, occludersOnly);

    auto surroundings = boundEnvironment();
    k.shading.rays = *rays;
    k.shading.hits = *hits;
    k.shading.materials = *boundMaterials;
    k.shading.lights = *lights;
    k.shading.radiance = *radiance;
    k.shading.lightRays = *lightRays;
    k.shading.environment = surroundings.cube;
    k.shading.environmentTint = surroundings.tintAndMaxLevel;
    k.shading.parameters = Vec4 {static_cast<float>(lightCount),
                                 static_cast<float>(materialCount),
                                 settings.rayBias,
                                 0.f};
    k.shading.frame = static_cast<std::uint32_t>(layer.frameCount);
    pass.dispatch(k.shading, size.width * samples, size.height);
    tracer->trace(pass,
                  TraceQuery::AnyHit,
                  {&*lightRays, rayCount},
                  *visibility,
                  occludersOnly);

    k.resolve.radiance = *radiance;
    k.resolve.visibility = *visibility;
    k.resolve.signal = target.signal;
    k.resolve.samples = static_cast<std::uint32_t>(samples);
    k.resolve.brightest = brightestBouncedRay(settings);
    pass.dispatch(k.resolve, size.width, size.height);
}

const GPU::Buffer* TracedLighting::result() const
{
    return opaque.hasResult && opaque.traced.has_value() ? &*opaque.traced : nullptr;
}

TraceGridSize TracedLighting::gridSize() const
{
    return opaque.grid;
}

const GPU::Buffer* TracedLighting::overlayResult() const
{
    return overlay.hasResult && overlay.traced.has_value() ? &*overlay.traced
                                                           : nullptr;
}

TraceGridSize TracedLighting::overlayGridSize() const
{
    return overlay.grid;
}

const GPU::Buffer* TracedLighting::overlaySurfaceRecords() const
{
    return overlay.surfaces.has_value() ? &*overlay.surfaces : nullptr;
}

const TraceDenoiser& TracedLighting::overlayDenoiser() const
{
    return overlay.reflectionFilter;
}

const Array<int, maxTracedShadowLights>& TracedLighting::shadowLights() const
{
    return shadowChannels;
}

const GPU::Buffer* TracedLighting::surfaceRecords() const
{
    return opaque.surfaces.has_value() ? &*opaque.surfaces : nullptr;
}

const TraceDenoiser& TracedLighting::reflectionDenoiser() const
{
    return opaque.reflectionFilter;
}

const TraceDenoiser& TracedLighting::shadowDenoiser() const
{
    return opaque.shadowFilter;
}

const TraceDenoiser& TracedLighting::occlusionDenoiser() const
{
    return opaque.occlusionFilter;
}

const TraceDenoiser& TracedLighting::globalIlluminationDenoiser() const
{
    return opaque.bouncedFilter;
}

void TracedLighting::resetHistory()
{
    opaque.reset();
    overlay.reset();
}
} // namespace EACPModels::Blocks
