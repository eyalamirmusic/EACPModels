#include "DepthOfField.h"

#include "../Textures/TargetSizes.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto resultFormat = GPU::TextureFormat::RGBA16Float;
} // namespace

DepthOfField::DepthOfField() = default;
DepthOfField::~DepthOfField() = default;
DepthOfField::DepthOfField(DepthOfField&&) noexcept = default;
DepthOfField& DepthOfField::operator=(DepthOfField&&) noexcept = default;

bool DepthOfField::render(GPU::Frame& frame,
                          const GPU::Texture& scene,
                          const GPU::Texture& depthImage,
                          const DepthOfFieldSettings& settings,
                          FocusDepth focusDepth)
{
    hasResult = false;

    auto width = scene.width();
    auto height = scene.height();

    if (!settings.enabled || width <= 0 || height <= 0 || !depthImage.isValid())
        return false;

    if (!program)
    {
        program = makeOwned<DepthOfFieldProgram>();
        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(resultFormat);
        descriptor.cullMode = GPU::CullMode::None;
        descriptor.depth = false;
        program->prepare(descriptor);
    }

    if (!program->pipeline().isValid())
        return false;

    if (!hasSize(target, width, height))
    {
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = resultFormat;
        descriptor.renderTarget = true;
        target = GPU::Device::shared().makeTexture(descriptor, nullptr);
    }

    if (!target->isValid())
        return false;

    program->sceneImage = scene;
    program->depthImage = depthImage;
    program->texelSize = Vec4 {1.f / static_cast<float>(width),
                               1.f / static_cast<float>(height),
                               static_cast<float>(width),
                               static_cast<float>(height)};
    program->lens = Vec4 {circleOfConfusionScale(settings, height),
                          settings.focusDistance,
                          std::max(settings.maxRadiusPixels, 0.f),
                          focusDepth == FocusDepth::TemporalHistory ? 1.f : 0.f};

    {
        auto descriptor = GPU::RenderPassDescriptor {};
        descriptor.label = "Depth of field";
        auto pass = frame.beginPass(*target, descriptor);
        pass.draw(*program);
    }

    hasResult = true;
    return true;
}

const GPU::Texture* DepthOfField::getResult() const
{
    return hasResult && target.has_value() ? &*target : nullptr;
}
} // namespace EACPModels::Blocks
