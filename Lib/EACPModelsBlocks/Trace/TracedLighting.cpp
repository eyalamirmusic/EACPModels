#include "TracedLighting.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>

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
    return denoiser;
}

TracedLightingSettings overlaySettingsFor(const TracedLightingSettings& settings)
{
    auto overlaySettings = settings;
    overlaySettings.shadows = false;
    overlaySettings.occlusion = false;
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

    bool prepare()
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
        auto valid = true;

        for (auto* kernel: all)
        {
            if (!kernel->isValid())
                kernel->prepare();

            valid = valid && kernel->isValid();
        }

        return valid;
    }
};

void TracedLighting::Layer::reset()
{
    reflectionFilter.reset();
    shadowFilter.reset();
    occlusionFilter.reset();
    frameCount = 0;
}

TracedLightingSettings
    tracedSettingsWithinTier(const TracedLightingSettings& settings)
{
    auto allowed = settings;
    allowed.occlusion = settings.occlusion && settings.tier.occlusion;
    return allowed;
}

std::int64_t TracedLightingBufferBytes::scratch() const
{
    return rays + hits + visibility + radiance;
}

std::int64_t TracedLightingBufferBytes::layer() const
{
    return surfaces + reflectionSignal + shadowSignal + occlusionSignal + traced
           + denoisers;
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
    auto denoiser = [&](bool on)
    { return on ? traceDenoiserBytes(grid.width, grid.height) : 0; };

    const auto& tier = settings.tier;
    auto reflectionRays = pixels * atLeastOne(tier.reflectionRaysPerPixel);
    auto shadowRays = settings.shadows ? pixels * maxTracedShadowLights
                                             * atLeastOne(tier.shadowRaysPerPixel)
                                       : 0;
    auto occlusionRays =
        settings.occlusion ? pixels * atLeastOne(tier.occlusionRaysPerPixel) : 0;
    auto tracedReflections = settings.reflections ? reflectionRays : 0;
    auto mostRays = std::max({tracedReflections, shadowRays, occlusionRays});
    auto mostVisibilityRays = std::max(shadowRays, occlusionRays);

    bytes.rays = buffer(true, mostRays * traceRayBytes);
    bytes.hits = buffer(
        settings.reflections,
        traceResultBytes(TraceQuery::ClosestHit, static_cast<int>(reflectionRays)));
    bytes.visibility = buffer(
        mostVisibilityRays > 0,
        traceResultBytes(TraceQuery::AnyHit, static_cast<int>(mostVisibilityRays)));
    bytes.radiance = buffer(settings.reflections, reflectionRays * traceRecordBytes);

    bytes.surfaces =
        buffer(true, pixels * traceSurfaceRecordCount * traceRecordBytes);
    bytes.reflectionSignal = buffer(settings.reflections, pixels * traceRecordBytes);
    bytes.shadowSignal = buffer(settings.shadows, pixels * traceRecordBytes);
    bytes.occlusionSignal = buffer(settings.occlusion, pixels * traceRecordBytes);
    bytes.traced =
        buffer(true, pixels * tracedLightingRecordCount * traceRecordBytes);
    bytes.denoisers = denoiser(settings.reflections) + denoiser(settings.shadows)
                      + denoiser(settings.occlusion);
    return bytes;
}

std::int64_t tracedLightingBytes(const TraceGridSize& grid,
                                 const TracedLightingSettings& settings)
{
    auto allowed = tracedSettingsWithinTier(settings);
    auto opaque = tracedLightingBufferBytes(grid, allowed);
    auto overlay = tracedLightingBufferBytes(grid, overlaySettingsFor(allowed));

    auto scratch = std::max(opaque.rays, overlay.rays)
                   + std::max(opaque.hits, overlay.hits)
                   + std::max(opaque.visibility, overlay.visibility)
                   + std::max(opaque.radiance, overlay.radiance);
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
    materials = recordStorageOf(traceMaterialRecords(materialsToUse));
    materialCount = atLeastOne(static_cast<int>(materialsToUse.size()));
    resetHistory();
    return sceneSet;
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
               + bytesOf(layer.traced) + layer.reflectionFilter.allocatedBytes()
               + layer.shadowFilter.allocatedBytes()
               + layer.occlusionFilter.allocatedBytes();
    };

    return bytesOf(rays) + bytesOf(hits) + bytesOf(visibility) + bytesOf(radiance)
           + layerBytes(opaque) + layerBytes(overlay);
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

    if (!kernels->prepare())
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

    sizedBuffer(layer.surfaces, bytes.surfaces);
    sizedBuffer(layer.reflectionSignal, bytes.reflectionSignal);
    sizedBuffer(layer.shadowSignal, bytes.shadowSignal);
    sizedBuffer(layer.occlusionSignal, bytes.occlusionSignal);
    sizedBuffer(layer.traced, bytes.traced);

    auto resized = [&](bool on, TraceDenoiser& filter)
    { return !on || filter.resize(size.width, size.height); };

    auto denoisersReady = resized(settings.reflections, layer.reflectionFilter)
                          && resized(settings.shadows, layer.shadowFilter)
                          && resized(settings.occlusion, layer.occlusionFilter);

    if (!denoisersReady || !lights.has_value() || !materials.has_value()
        || !fallbackCube->isValid())
        return false;

    layer.grid = size;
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
    auto pass = frame.beginCompute("Traced lighting");

    auto& kernel = kernels->surface;
    setSurfaceInputs(kernel, camera, surfaceImage, motionImage, *opaque.surfaces);
    pass.dispatch(kernel, opaque.grid.width, opaque.grid.height);

    traceLayer(pass, opaque, motionImage, camera, settings);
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
    auto grid =
        tracedLightingGrid(frontSurface.width(), frontSurface.height(), allowed);

    if (!canTrace(overlaySettings) || !prepare(overlay, grid, overlaySettings))
        return false;

    tracer->prepare(frame);
    auto pass = frame.beginCompute("Traced lighting overlay");

    auto& kernel = kernels->overlaySurface;
    setSurfaceInputs(kernel, camera, frontSurface, frontMotion, *overlay.surfaces);
    kernel.behindMotionImage = behindMotion;
    pass.dispatch(kernel, overlay.grid.width, overlay.grid.height);

    traceLayer(pass, overlay, frontMotion, camera, overlaySettings);
    return true;
}

void TracedLighting::traceLayer(GPU::ComputePass& pass,
                                Layer& layer,
                                const GPU::Texture& motionImage,
                                const TraceCamera& camera,
                                const TracedLightingSettings& settings)
{
    const auto& tier = settings.tier;
    auto& k = *kernels;
    const auto& size = layer.grid;
    auto pixels = size.pixels();
    auto& layerSurfaces = *layer.surfaces;
    auto denoiser = denoiserFor(settings);
    auto visibilityDenoiser = visibilityDenoiserFor(settings);

    if (settings.reflections)
    {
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

        const auto* cube = environment.cube != nullptr && environment.cube->isValid()
                               ? environment.cube
                               : &*fallbackCube;
        auto maxLevel = cube == environment.cube ? environment.maxLevel : 0.f;
        k.shading.rays = *rays;
        k.shading.hits = *hits;
        k.shading.surfaces = layerSurfaces;
        k.shading.materials = *materials;
        k.shading.lights = *lights;
        k.shading.radiance = *radiance;
        k.shading.environment = *cube;
        k.shading.environmentTint = Vec4 {
            environment.tint.x, environment.tint.y, environment.tint.z, maxLevel};
        k.shading.counts = Vec4 {static_cast<float>(samples),
                                 static_cast<float>(lightCount),
                                 static_cast<float>(materialCount),
                                 0.f};
        pass.dispatch(k.shading, size.width * samples, size.height);

        k.radianceResolve.radiance = *radiance;
        k.radianceResolve.signal = *layer.reflectionSignal;
        k.radianceResolve.samples = static_cast<std::uint32_t>(samples);
        pass.dispatch(k.radianceResolve, size.width, size.height);

        layer.reflectionFilter.denoise(
            pass, *layer.reflectionSignal, layerSurfaces, 2, denoiser, &motionImage);
    }

    auto traceVisibility = [&](GPU::ComputeProgram& rayKernel,
                               SurfaceRayUniforms& common,
                               VisibilityResolveKernel& resolve,
                               GPU::Buffer& signal,
                               TraceDenoiser& filter,
                               int lanes,
                               int samples)
    {
        common.set(layerSurfaces,
                   *rays,
                   samples,
                   layer.frameCount,
                   settings.rayBias,
                   settings.rayBiasPerDepth);
        pass.dispatch(rayKernel, size.width * lanes * samples, size.height);

        tracer->trace(pass,
                      TraceQuery::AnyHit,
                      {&*rays, pixels * lanes * samples},
                      *visibility,
                      TraceOptions {.mask = tracedOccluderMask});

        resolve.visibility = *visibility;
        resolve.surfaces = layerSurfaces;
        resolve.signal = signal;
        resolve.samples = static_cast<std::uint32_t>(samples);
        resolve.lanes = static_cast<std::uint32_t>(lanes);
        pass.dispatch(resolve, size.width, size.height);

        filter.denoise(
            pass, signal, layerSurfaces, 2, visibilityDenoiser, &motionImage);
    };

    if (settings.shadows)
    {
        k.shadowRays.lights = *lights;
        k.shadowRays.lightIndices = Vec4 {static_cast<float>(shadowChannels[0]),
                                          static_cast<float>(shadowChannels[1]),
                                          static_cast<float>(shadowChannels[2]),
                                          0.f};
        traceVisibility(k.shadowRays,
                        k.shadowRays.common,
                        k.shadowResolve,
                        *layer.shadowSignal,
                        layer.shadowFilter,
                        maxTracedShadowLights,
                        atLeastOne(tier.shadowRaysPerPixel));
    }

    if (settings.occlusion)
    {
        k.occlusionRays.parameters = Vec4 {settings.occlusionRadius, 0.f, 0.f, 0.f};
        traceVisibility(k.occlusionRays,
                        k.occlusionRays.common,
                        k.occlusionResolve,
                        *layer.occlusionSignal,
                        layer.occlusionFilter,
                        1,
                        atLeastOne(tier.occlusionRaysPerPixel));
    }

    auto resultOr = [&](bool on, const TraceDenoiser& filter) -> const GPU::Buffer&
    {
        const auto* result = on ? filter.resultBuffer() : nullptr;
        return result != nullptr ? *result : layerSurfaces;
    };

    k.compose.surfaces = layerSurfaces;
    k.compose.reflections = resultOr(settings.reflections, layer.reflectionFilter);
    k.compose.shadows = resultOr(settings.shadows, layer.shadowFilter);
    k.compose.occlusion = resultOr(settings.occlusion, layer.occlusionFilter);
    k.compose.traced = *layer.traced;
    k.compose.effects = Vec4 {settings.reflections ? 1.f : 0.f,
                              settings.shadows ? 1.f : 0.f,
                              settings.occlusion ? 1.f : 0.f,
                              tier.reflectionRoughnessCutoff};
    pass.dispatch(k.compose, size.width, size.height);

    ++layer.frameCount;
    layer.hasResult = true;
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

void TracedLighting::resetHistory()
{
    opaque.reset();
    overlay.reset();
}
} // namespace EACPModels::Blocks
