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
} // namespace

struct TracedLighting::Kernels
{
    GBufferSurfaceKernel surface;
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
        auto all = Array<GPU::ComputeProgram*, 9> {&surface,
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

bool TracedLighting::prepare(const TraceGridSize& size,
                             const TracedLightingSettings& settings)
{
    if (!kernels)
        kernels = makeOwned<Kernels>();

    if (!kernels->prepare())
        return false;

    if (!fallbackCube.has_value())
        fallbackCube = makeWhiteCube();

    if (!lights.has_value())
        setLights({});

    const auto& tier = settings.tier;
    auto pixels = static_cast<std::int64_t>(size.pixels());
    auto reflectionRays = pixels * atLeastOne(tier.reflectionRaysPerPixel);
    auto shadowRays =
        pixels * maxTracedShadowLights * atLeastOne(tier.shadowRaysPerPixel);
    auto occlusionRays = pixels * atLeastOne(tier.occlusionRaysPerPixel);
    auto mostRays = std::max({reflectionRays, shadowRays, occlusionRays});

    sizedBuffer(surfaces, pixels * traceSurfaceRecordCount * traceRecordBytes);
    sizedBuffer(rays, mostRays * traceRayBytes);
    sizedBuffer(
        hits,
        traceResultBytes(TraceQuery::ClosestHit, static_cast<int>(reflectionRays)));
    sizedBuffer(visibility, std::max(shadowRays, occlusionRays) * 4);
    sizedBuffer(radiance, reflectionRays * traceRecordBytes);
    sizedBuffer(reflectionSignal, pixels * traceRecordBytes);
    sizedBuffer(shadowSignal, pixels * traceRecordBytes);
    sizedBuffer(occlusionSignal, pixels * traceRecordBytes);
    sizedBuffer(traced, pixels * tracedLightingRecordCount * traceRecordBytes);

    auto denoisersReady =
        (!settings.reflections || reflectionFilter.resize(size.width, size.height))
        && (!settings.shadows || shadowFilter.resize(size.width, size.height))
        && (!settings.occlusion || occlusionFilter.resize(size.width, size.height));

    return denoisersReady && lights.has_value() && materials.has_value()
           && fallbackCube->isValid();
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
        hasResult = false;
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
    hasResult = false;

    if (!settings.anyEnabled() || !sceneSet || !GPU::Device::shared().isValid())
        return false;

    auto size = fitTraceGrid(
        traceGridSize(surfaceImage.width(), surfaceImage.height(), settings.tier),
        settings.tier);

    if (size.pixels() <= 0 || !prepare(size, settings))
        return false;

    grid = size;
    const auto& tier = settings.tier;
    auto& k = *kernels;
    auto pixels = grid.pixels();
    auto denoiser = denoiserFor(settings);
    auto visibilityDenoiser = visibilityDenoiserFor(settings);

    tracer->prepare(frame);
    auto pass = frame.beginCompute("Traced lighting");

    k.surface.camera.set(camera);
    k.surface.surfaceImage = surfaceImage;
    k.surface.motionImage = motionImage;
    k.surface.surfaces = *surfaces;
    k.surface.fullSize = Vec4 {static_cast<float>(surfaceImage.width()),
                               static_cast<float>(surfaceImage.height()),
                               0.f,
                               0.f};
    pass.dispatch(k.surface, grid.width, grid.height);

    if (settings.reflections)
    {
        auto samples = atLeastOne(tier.reflectionRaysPerPixel);
        k.reflectionRays.common.set(*surfaces,
                                    *rays,
                                    samples,
                                    frameCount,
                                    settings.rayBias,
                                    settings.rayBiasPerDepth);
        k.reflectionRays.eye = Vec4 {camera.eye.x, camera.eye.y, camera.eye.z, 0.f};
        k.reflectionRays.parameters = Vec4 {
            tier.reflectionRoughnessCutoff, settings.mirrorRoughness, 0.f, 0.f};
        pass.dispatch(k.reflectionRays, grid.width * samples, grid.height);

        tracer->trace(
            pass, TraceQuery::ClosestHit, {&*rays, pixels * samples}, *hits);

        const auto* cube = environment.cube != nullptr && environment.cube->isValid()
                               ? environment.cube
                               : &*fallbackCube;
        auto maxLevel = cube == environment.cube ? environment.maxLevel : 0.f;
        k.shading.rays = *rays;
        k.shading.hits = *hits;
        k.shading.surfaces = *surfaces;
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
        pass.dispatch(k.shading, grid.width * samples, grid.height);

        k.radianceResolve.radiance = *radiance;
        k.radianceResolve.signal = *reflectionSignal;
        k.radianceResolve.samples = static_cast<std::uint32_t>(samples);
        pass.dispatch(k.radianceResolve, grid.width, grid.height);

        reflectionFilter.denoise(
            pass, *reflectionSignal, *surfaces, 2, denoiser, &motionImage);
    }

    auto traceVisibility = [&](GPU::ComputeProgram& rayKernel,
                               SurfaceRayUniforms& common,
                               VisibilityResolveKernel& resolve,
                               GPU::Buffer& signal,
                               TraceDenoiser& filter,
                               int lanes,
                               int samples)
    {
        common.set(*surfaces,
                   *rays,
                   samples,
                   frameCount,
                   settings.rayBias,
                   settings.rayBiasPerDepth);
        pass.dispatch(rayKernel, grid.width * lanes * samples, grid.height);

        tracer->trace(pass,
                      TraceQuery::AnyHit,
                      {&*rays, pixels * lanes * samples},
                      *visibility,
                      TraceOptions {.mask = tracedOccluderMask});

        resolve.visibility = *visibility;
        resolve.surfaces = *surfaces;
        resolve.signal = signal;
        resolve.samples = static_cast<std::uint32_t>(samples);
        resolve.lanes = static_cast<std::uint32_t>(lanes);
        pass.dispatch(resolve, grid.width, grid.height);

        filter.denoise(pass, signal, *surfaces, 2, visibilityDenoiser, &motionImage);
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
                        *shadowSignal,
                        shadowFilter,
                        maxTracedShadowLights,
                        atLeastOne(tier.shadowRaysPerPixel));
    }

    if (settings.occlusion)
    {
        k.occlusionRays.parameters = Vec4 {settings.occlusionRadius, 0.f, 0.f, 0.f};
        traceVisibility(k.occlusionRays,
                        k.occlusionRays.common,
                        k.occlusionResolve,
                        *occlusionSignal,
                        occlusionFilter,
                        1,
                        atLeastOne(tier.occlusionRaysPerPixel));
    }

    auto resultOr = [&](bool on, const TraceDenoiser& filter) -> const GPU::Buffer&
    {
        const auto* result = on ? filter.resultBuffer() : nullptr;
        return result != nullptr ? *result : *surfaces;
    };

    k.compose.surfaces = *surfaces;
    k.compose.reflections = resultOr(settings.reflections, reflectionFilter);
    k.compose.shadows = resultOr(settings.shadows, shadowFilter);
    k.compose.occlusion = resultOr(settings.occlusion, occlusionFilter);
    k.compose.traced = *traced;
    k.compose.effects = Vec4 {settings.reflections ? 1.f : 0.f,
                              settings.shadows ? 1.f : 0.f,
                              settings.occlusion ? 1.f : 0.f,
                              tier.reflectionRoughnessCutoff};
    pass.dispatch(k.compose, grid.width, grid.height);

    ++frameCount;
    hasResult = true;
    return true;
}

const GPU::Buffer* TracedLighting::result() const
{
    return hasResult && traced.has_value() ? &*traced : nullptr;
}

TraceGridSize TracedLighting::gridSize() const
{
    return grid;
}

const Array<int, maxTracedShadowLights>& TracedLighting::shadowLights() const
{
    return shadowChannels;
}

const GPU::Buffer* TracedLighting::surfaceRecords() const
{
    return surfaces.has_value() ? &*surfaces : nullptr;
}

const TraceDenoiser& TracedLighting::reflectionDenoiser() const
{
    return reflectionFilter;
}

const TraceDenoiser& TracedLighting::shadowDenoiser() const
{
    return shadowFilter;
}

const TraceDenoiser& TracedLighting::occlusionDenoiser() const
{
    return occlusionFilter;
}

void TracedLighting::resetHistory()
{
    reflectionFilter.reset();
    shadowFilter.reset();
    occlusionFilter.reset();
    frameCount = 0;
}
} // namespace EACPModels::Blocks
