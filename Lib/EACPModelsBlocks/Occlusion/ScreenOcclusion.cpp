#include "ScreenOcclusion.h"

#include <algorithm>
#include <cstdint>

namespace EACPModels::Blocks
{
struct ScreenOcclusion::Kernels
{
    void prepare()
    {
        surface.prepare();
        occlusion.prepare();
        blur.prepare();
        compose.prepare();
    }

    bool isValid() const
    {
        return surface.isValid() && occlusion.isValid() && blur.isValid()
               && compose.isValid();
    }

    GBufferSurfaceKernel surface;
    ScreenOcclusionKernel occlusion;
    ScreenOcclusionBlurKernel blur;
    ScreenOcclusionComposeKernel compose;
};

ScreenOcclusion::ScreenOcclusion() = default;
ScreenOcclusion::~ScreenOcclusion() = default;
ScreenOcclusion::ScreenOcclusion(ScreenOcclusion&&) noexcept = default;
ScreenOcclusion& ScreenOcclusion::operator=(ScreenOcclusion&&) noexcept = default;

bool ScreenOcclusion::prepare(int width, int height)
{
    if (width <= 0 || height <= 0)
        return false;

    if (!kernels)
    {
        kernels = makeOwned<Kernels>();
        kernels->prepare();
    }

    if (!kernels->isValid())
        return false;

    auto wanted = TraceGridSize {(width + 1) / 2, (height + 1) / 2};

    if (grid != wanted)
    {
        auto makeRecords = [&](int perPixel)
        {
            auto bytes = static_cast<std::int64_t>(wanted.pixels()) * perPixel
                         * static_cast<std::int64_t>(sizeof(Vec4));
            return GPU::Device::shared().makeBuffer(bytes,
                                                    GPU::BufferUsage::Storage);
        };

        surfaces = makeRecords(traceSurfaceRecordCount);
        occlusion = makeRecords(1);
        blurred = makeRecords(1);
        records = makeRecords(1);
        grid = wanted;
    }

    return surfaces->isValid() && occlusion->isValid() && blurred->isValid()
           && records->isValid();
}

bool ScreenOcclusion::render(GPU::Frame& frame,
                             const GBufferTargets& gBuffer,
                             const TraceCamera& camera,
                             const ScreenOcclusionSettings& settings)
{
    const auto* surface = gBuffer.getSurface();
    const auto* motion = gBuffer.getMotion();
    hasResult = false;

    return surface != nullptr && motion != nullptr
           && render(frame, *surface, *motion, camera, settings);
}

bool ScreenOcclusion::render(GPU::Frame& frame,
                             const GPU::Texture& surfaceImage,
                             const GPU::Texture& motionImage,
                             const TraceCamera& camera,
                             const ScreenOcclusionSettings& settings)
{
    hasResult = false;

    if (!settings.enabled || !prepare(surfaceImage.width(), surfaceImage.height()))
        return false;

    // As much of the picture's height as the radius may cover, which bounds
    // the cost of a surface close to the camera.
    constexpr auto widestRadius = 0.2f;
    auto height = static_cast<float>(grid.height);
    auto& k = *kernels;

    auto dispatch = [&](std::string_view label, GPU::ComputeProgram& kernel)
    { frame.beginCompute(label).dispatch(kernel, grid.width, grid.height); };

    k.surface.camera.set(camera);
    k.surface.surfaceImage = surfaceImage;
    k.surface.motionImage = motionImage;
    k.surface.surfaces = *surfaces;
    k.surface.fullSize = Vec4 {static_cast<float>(surfaceImage.width()),
                               static_cast<float>(surfaceImage.height()),
                               0.f,
                               0.f};
    dispatch("Screen occlusion surfaces", k.surface);

    k.occlusion.surfaces = *surfaces;
    k.occlusion.occlusion = *occlusion;
    k.occlusion.reach = Vec4 {std::max(settings.radius, 0.f),
                              std::max(settings.intensity, 0.f),
                              std::max(settings.contactDistance, 0.f),
                              std::max(settings.contactIntensity, 0.f)};
    k.occlusion.lens = Vec4 {0.5f * height / std::max(length(camera.up), 1e-4f),
                             widestRadius * height,
                             std::max(settings.contactOnDirectLight, 0.f),
                             0.f};
    dispatch("Screen occlusion", k.occlusion);

    k.blur.surfaces = *surfaces;
    k.blur.occlusion = *occlusion;
    k.blur.blurred = *blurred;
    dispatch("Screen occlusion rows", k.blur);

    k.compose.surfaces = *surfaces;
    k.compose.occlusion = *blurred;
    k.compose.records = *records;
    dispatch("Screen occlusion columns", k.compose);

    hasResult = true;
    return true;
}

const GPU::Buffer* ScreenOcclusion::result() const
{
    return hasResult ? &*records : nullptr;
}

TraceGridSize ScreenOcclusion::gridSize() const
{
    return grid;
}
} // namespace EACPModels::Blocks
