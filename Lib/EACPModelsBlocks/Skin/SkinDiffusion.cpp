#include "SkinDiffusion.h"

#include "../Textures/TargetSizes.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto skinDiffusionFormat = GPU::TextureFormat::RGBA16Float;

GPU::RenderPipelineDescriptor skinDiffusionPipeline()
{
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(skinDiffusionFormat);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    return descriptor;
}

void keepSkinTarget(std::optional<GPU::Texture>& texture, int width, int height)
{
    if (hasSize(texture, width, height))
        return;

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = skinDiffusionFormat;
    descriptor.renderTarget = true;
    texture = GPU::Device::shared().makeTexture(descriptor, nullptr);
}

bool isSameProfile(const SkinProfile& first, const SkinProfile& second)
{
    return first.scatterRadius == second.scatterRadius
           && first.surfaceAlbedo == second.surfaceAlbedo;
}

float widestScatterRadius(const SkinProfile& profile)
{
    const auto& radius = profile.scatterRadius;
    return std::max({radius.x, radius.y, radius.z, 0.f});
}
} // namespace

void SkinDiffusion::prepareTaps(const SkinProfile& profile, int sampleCount)
{
    if (taps.has_value() && taps->isValid() && tapsSampleCount == sampleCount
        && isSameProfile(tapsProfile, profile))
        return;

    auto kernel = skinBlurKernel(profile, sampleCount);
    auto widest = widestScatterRadius(profile);
    auto records = Vector<Vec4> {};

    for (const auto& tap: kernel)
    {
        auto offset = widest > 0.f ? tap.offset / widest : 0.f;
        records.add({offset, tap.weight.x, tap.weight.y, tap.weight.z});
    }

    taps = GPU::Device::shared().makeBuffer(records, GPU::BufferUsage::Storage);
    tapsProfile = profile;
    tapsSampleCount = sampleCount;
    tapCount = records.size();
    tapReach = records.back().x;
}

bool SkinDiffusion::prepare(int width,
                            int height,
                            const SkinDiffusionSettings& settings)
{
    auto giveCorners = [](SkinDiffusionProgram& made)
    { made.setVertices(fullscreenCorners); };

    if (!program.prepare(skinDiffusionPipeline(), giveCorners))
        return false;

    prepareTaps(settings.profile,
                std::clamp(settings.sampleCount, 1, maxSkinDiffusionSamples));
    keepSkinTarget(rows, width, height);
    keepSkinTarget(target, width, height);
    return taps->isValid() && rows->isValid() && target->isValid();
}

bool SkinDiffusion::render(GPU::Frame& frame,
                           const GPU::Texture& diffuseLight,
                           const GPU::Texture& albedo,
                           Vec2 projectionScale,
                           const SkinDiffusionSettings& settings)
{
    hasResult = false;

    auto width = diffuseLight.width();
    auto height = diffuseLight.height();

    if (width <= 0 || height <= 0 || !diffuseLight.isValid() || !albedo.isValid()
        || !prepare(width, height, settings))
        return false;

    auto across = static_cast<float>(width);
    auto down = static_cast<float>(height);

    auto draw = [&](const GPU::Texture& source,
                    const GPU::Texture& destination,
                    Vec2 pixelStep,
                    float pixelsPerMetre,
                    std::string_view label)
    {
        program->lightImage = source;
        program->albedoImage = albedo;
        program->taps = *taps;
        program->axis = Vec4 {pixelStep.x, pixelStep.y, across, down};
        program->spread = Vec4 {static_cast<float>(tapCount),
                                tapReach,
                                std::max(settings.depthSoftness, 0.f),
                                pixelsPerMetre};

        auto descriptor = GPU::RenderPassDescriptor {};
        descriptor.label = label;
        auto pass = frame.beginPass(destination, descriptor);
        pass.draw(*program);
    };

    // Clip space is two units across the image.
    draw(diffuseLight,
         *rows,
         {1.f / across, 0.f},
         projectionScale.x * across * 0.5f,
         "Skin diffusion rows");
    draw(*rows,
         *target,
         {0.f, 1.f / down},
         projectionScale.y * down * 0.5f,
         "Skin diffusion columns");

    hasResult = true;
    return true;
}

const GPU::Texture* SkinDiffusion::getResult() const
{
    return hasResult ? &*target : nullptr;
}
} // namespace EACPModels::Blocks
