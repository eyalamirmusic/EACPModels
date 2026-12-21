#include "TracedLighting.h"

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

GPU::Buffer& TracedLighting::sizedBuffer(std::optional<GPU::Buffer>& buffer,
                                         std::int64_t bytes)
{
    auto wanted = std::max<std::int64_t>(bytes, traceRecordBytes);

    if (!buffer.has_value() || !buffer->isValid() || buffer->size() < wanted)
        buffer = GPU::Device::shared().makeBuffer(wanted, GPU::BufferUsage::Storage);

    return *buffer;
}

bool TracedLighting::canTrace(const TracedLightingSettings& settings) const
{
    return settings.anyEnabled() && sceneSet && GPU::Device::shared().isValid();
}

bool TracedLighting::prepare(Layer& layer,
                             const GPU::Texture& surfaceImage,
                             const TracedLightingSettings& settings)
{
    const auto& tier = settings.tier;
    auto size = fitTraceGrid(
        traceGridSize(surfaceImage.width(), surfaceImage.height(), tier), tier);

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

    auto pixels = static_cast<std::int64_t>(size.pixels());
    auto reflectionRays = pixels * atLeastOne(tier.reflectionRaysPerPixel);
    auto shadowRays =
        pixels * maxTracedShadowLights * atLeastOne(tier.shadowRaysPerPixel);
    auto occlusionRays = pixels * atLeastOne(tier.occlusionRaysPerPixel);
    auto mostRays = std::max({reflectionRays, shadowRays, occlusionRays});

    sizedBuffer(rays, mostRays * traceRayBytes);
    sizedBuffer(
        hits,
        traceResultBytes(TraceQuery::ClosestHit, static_cast<int>(reflectionRays)));
    sizedBuffer(visibility, std::max(shadowRays, occlusionRays) * 4);
    sizedBuffer(radiance, reflectionRays * traceRecordBytes);

    sizedBuffer(layer.surfaces, pixels * traceSurfaceRecordCount * traceRecordBytes);
    sizedBuffer(layer.reflectionSignal, pixels * traceRecordBytes);
    sizedBuffer(layer.shadowSignal, pixels * traceRecordBytes);
    sizedBuffer(layer.occlusionSignal, pixels * traceRecordBytes);
    sizedBuffer(layer.traced, pixels * tracedLightingRecordCount * traceRecordBytes);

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
                            const TracedLightingSettings& settings)
{
    opaque.hasResult = false;

    if (!canTrace(settings) || !prepare(opaque, surfaceImage, settings))
        return false;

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
    auto overlaySettings = overlaySettingsFor(settings);

    if (!canTrace(overlaySettings)
        || !prepare(overlay, frontSurface, overlaySettings))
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
