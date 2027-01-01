#include "SkinLayers.h"

#include <EACPModelsBlocks/Textures/TargetSizes.h>

namespace EACPModels::Render
{
namespace
{
constexpr auto skinTargetCount = 3;

GPU::Texture makeSkinTarget(int width, int height, bool withDepth)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = SkinLayers::format;
    descriptor.renderTarget = true;
    descriptor.depth = withDepth;
    descriptor.sampleableDepth = withDepth;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}
} // namespace

void SkinLayers::addTargetsTo(GPU::RenderPipelineDescriptor& pipeline)
{
    pipeline.colorFormat = GPU::pixelFormatFor(format);

    for (int extra = 1; extra < skinTargetCount; ++extra)
    {
        auto target = GPU::ColorTargetState {};
        target.format = pipeline.colorFormat;
        pipeline.extraColorTargets.add(target);
    }
}

bool SkinLayers::prepare(int width, int height)
{
    spread = nullptr;

    if (Blocks::hasSize(light, width, height) && isValid())
        return true;

    light = makeSkinTarget(width, height, true);
    colour = makeSkinTarget(width, height, false);
    shine = makeSkinTarget(width, height, false);

    if (isValid())
        return true;

    release();
    return false;
}

void SkinLayers::release()
{
    light.reset();
    colour.reset();
    shine.reset();
    spread = nullptr;
}

bool SkinLayers::isValid() const
{
    return light.has_value() && light->isValid() && light->hasSampleableDepth()
           && colour.has_value() && colour->isValid() && shine.has_value()
           && shine->isValid();
}

GPU::RenderPass SkinLayers::beginPass(GPU::Frame& frame) const
{
    constexpr auto nothing = eacp::Graphics::Color {0.f, 0.f, 0.f, 0.f};
    auto targets = Array<GPU::ColorTarget, skinTargetCount> {};
    targets[skinLightTarget] = {&*light, nothing};
    targets[skinColourTarget] = {&*colour, nothing};
    targets[skinShineTarget] = {&*shine, nothing};

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Skin layers";
    descriptor.depthAction = GPU::DepthAction::Keep;
    return frame.beginMultiTargetPass(
        Span<const GPU::ColorTarget>(targets.data(), targets.size()), descriptor);
}

void SkinLayers::spreadLight(GPU::Frame& frame,
                             const Mat4& projection,
                             const Blocks::SkinProfile& profile)
{
    auto settings = Blocks::SkinDiffusionSettings {};
    settings.profile = profile;
    auto scale = Vec2 {projection.at(0, 0), projection.at(1, 1)};

    if (diffusion.render(frame, *light, *colour, scale, settings))
        spread = diffusion.getResult();
}

bool SkinLayers::prepareComposite(GPU::PixelFormat colourFormat)
{
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = colourFormat;
    pipeline.cullMode = GPU::CullMode::None;
    pipeline.depth = true;
    pipeline.depthCompare = GPU::DepthCompare::LessEqual;
    pipeline.depthWrite = true;
    return compositeProgram.prepare(pipeline, [](SkinCompositeShader&) {});
}

void SkinLayers::composite(GPU::RenderPass& pass)
{
    compositeProgram->lightImage = spread != nullptr ? *spread : *light;
    compositeProgram->colourImage = *colour;
    compositeProgram->shineImage = *shine;
    compositeProgram->depthImage = *light;
    pass.draw(*compositeProgram);
}

bool SkinLayers::isPrecompiled() const
{
    return wasComposited()
           && compositeProgram->isPrecompiled(GPU::OverrideValues {});
}
} // namespace EACPModels::Render
