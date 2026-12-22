#include "ScaledTarget.h"

#include "../Textures/TargetSizes.h"

namespace EACPModels::Blocks
{
namespace
{
GPU::Texture makeSceneTarget(const UpscaleSize& size,
                             GPU::TextureFormat format,
                             const ScaledTargetSettings& settings)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size.width;
    descriptor.height = size.height;
    descriptor.format = format;
    descriptor.renderTarget = true;
    descriptor.depth = settings.depth;
    descriptor.sampleCount = settings.sampleCount;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

Vec4 texelSizeOf(const UpscaleSize& size)
{
    auto width = static_cast<float>(size.width);
    auto height = static_cast<float>(size.height);
    return {1.f / width, 1.f / height, width, height};
}
} // namespace

void ScaledTarget::prepare(const GPU::Frame& frame,
                           float renderScale,
                           const ScaledTargetSettings& settings)
{
    auto pixels = frame.pixelSize();
    outputSize = {static_cast<int>(pixels.x), static_cast<int>(pixels.y)};
    inputSize = getUpscaleInputSize(outputSize, renderScale);

    auto format = frame.drawableFormat();

    if (inputSize == outputSize || !prepareProgram(format, settings)
        || !prepareScene(format, settings))
    {
        scene.reset();
        inputSize = outputSize;
    }
}

bool ScaledTarget::prepareProgram(GPU::TextureFormat format,
                                  const ScaledTargetSettings& settings)
{
    if (!program || preparedFormat != format || preparedSettings != settings)
    {
        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(format);
        descriptor.sampleCount = settings.sampleCount;
        descriptor.depth = settings.depth;
        descriptor.depthCompare = GPU::DepthCompare::Always;
        descriptor.depthWrite = false;

        program = makeOwned<UpscaleProgram>();
        program->prepare(descriptor);
        preparedFormat = format;
        preparedSettings = settings;
    }

    return program->pipeline().isValid();
}

bool ScaledTarget::prepareScene(GPU::TextureFormat format,
                                const ScaledTargetSettings& settings)
{
    if (!hasSize(scene, inputSize.width, inputSize.height) || sceneFormat != format
        || sceneSettings != settings)
    {
        scene = makeSceneTarget(inputSize, format, settings);
        sceneFormat = format;
        sceneSettings = settings;
    }

    return scene->isValid();
}

bool ScaledTarget::isScaled() const
{
    return scene.has_value();
}

UpscaleSize ScaledTarget::getInputSize() const
{
    return inputSize;
}

UpscaleSize ScaledTarget::getOutputSize() const
{
    return outputSize;
}

GPU::RenderPass
    ScaledTarget::beginScenePass(GPU::Frame& frame,
                                 const GPU::RenderPassDescriptor& descriptor)
{
    return isScaled() ? frame.beginPass(*scene, descriptor)
                      : frame.beginPass(descriptor);
}

void ScaledTarget::present(GPU::RenderPass& pass)
{
    if (!isScaled())
        return;

    program->image = *scene;
    program->texelSize = texelSizeOf(inputSize);
    program->outputTexelSize = texelSizeOf(outputSize);
    pass.draw(*program);
}

const GPU::Texture* ScaledTarget::getScene() const
{
    return isScaled() ? &*scene : nullptr;
}
} // namespace EACPModels::Blocks
