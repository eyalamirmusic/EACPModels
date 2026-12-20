#include "TemporalUpscaling.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto outputFormat = GPU::TextureFormat::RGBA16Float;

bool isEmpty(const UpscaleSize& size)
{
    return size.width <= 0 || size.height <= 0;
}

bool hasSize(const GPU::Texture& texture, const UpscaleSize& size)
{
    return texture.isValid() && texture.width() == size.width
           && texture.height() == size.height;
}

int scaledSide(int side, float scale)
{
    auto scaled = std::lround(static_cast<double>(side) * scale);
    return std::max(static_cast<int>(scaled), 1);
}

// MetalFX writes a render target, so an output that is one too spares it a
// copy; where a texture cannot be both, a compute target alone.
std::optional<GPU::Texture> makeOutput(const UpscaleSize& size)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size.width;
    descriptor.height = size.height;
    descriptor.format = outputFormat;
    descriptor.computeWrite = true;
    descriptor.renderTarget = true;

    auto& device = GPU::Device::shared();
    auto texture = device.makeTexture(descriptor, nullptr);

    if (!texture.isValid())
    {
        descriptor.renderTarget = false;
        texture = device.makeTexture(descriptor, nullptr);
    }

    if (!texture.isValid())
        return std::nullopt;

    return texture;
}

// A G-buffer's motion runs from last frame's position to this one's; the
// upscaler's runs the other way.
const auto gBufferMotionScale = Vec2 {-1.f, -1.f};
} // namespace

float clampRenderScale(float renderScale)
{
    if (std::isnan(renderScale))
        return maximumRenderScale;

    return std::clamp(renderScale, minimumRenderScale, maximumRenderScale);
}

UpscaleSize getUpscaleInputSize(const UpscaleSize& output, float renderScale)
{
    if (isEmpty(output))
        return {};

    auto scale = clampRenderScale(renderScale);
    return {scaledSide(output.width, scale), scaledSide(output.height, scale)};
}

float getRenderScaleForPixelBudget(int outputWidth,
                                   int outputHeight,
                                   double budgetPixels)
{
    auto outputPixels =
        static_cast<double>(outputWidth) * static_cast<double>(outputHeight);

    if (outputWidth <= 0 || outputHeight <= 0 || budgetPixels >= outputPixels)
        return maximumRenderScale;

    auto scale = std::sqrt(std::max(budgetPixels, 0.0) / outputPixels);
    return clampRenderScale(static_cast<float>(scale));
}

TemporalUpscaling::TemporalUpscaling() = default;
TemporalUpscaling::~TemporalUpscaling() = default;
TemporalUpscaling::TemporalUpscaling(TemporalUpscaling&&) noexcept = default;
TemporalUpscaling&
    TemporalUpscaling::operator=(TemporalUpscaling&&) noexcept = default;

Vec2 TemporalUpscaling::beginFrame(const UpscaleSize& input,
                                   const UpscaleSize& outputToUse,
                                   const UpscalingSettings& settings)
{
    if (!settings.enabled || isEmpty(input) || isEmpty(outputToUse))
    {
        upscaler.reset();
        output.reset();
        inputSize = {};
        outputSize = {};
        current = {};
        phaseCount = 1;
        hasResult = false;
        resetHistory();
        jitter = {};
        return jitter;
    }

    if (input != inputSize || outputToUse != outputSize || settings != current)
    {
        upscaler.reset();
        output.reset();
        hasResult = false;
        inputSize = input;
        outputSize = outputToUse;
        current = settings;
        phaseCount = GPU::temporalJitterPhaseCount(input.width, outputToUse.width);
        resetHistory();
    }
    else
    {
        ++frameIndex;
    }

    jitter = GPU::temporalJitter(frameIndex, phaseCount);
    return jitter;
}

Vec2 TemporalUpscaling::getJitter() const
{
    return jitter;
}

int TemporalUpscaling::getFrameIndex() const
{
    return frameIndex;
}

int TemporalUpscaling::getPhaseCount() const
{
    return phaseCount;
}

UpscaleSize TemporalUpscaling::getInputSize() const
{
    return inputSize;
}

UpscaleSize TemporalUpscaling::getOutputSize() const
{
    return outputSize;
}

const GPU::Texture* TemporalUpscaling::getResult() const
{
    return hasResult && output.has_value() ? &*output : nullptr;
}

bool TemporalUpscaling::isNative() const
{
    return upscaler.has_value() && upscaler->isNative();
}

void TemporalUpscaling::resetHistory()
{
    historyValid = false;
    frameIndex = 0;
}

bool TemporalUpscaling::prepare(GPU::TextureFormat motionFormat)
{
    if (upscaler && upscaler->getDescriptor().motion != motionFormat)
        upscaler.reset();

    if (!upscaler)
    {
        auto descriptor = GPU::TemporalUpscalerDescriptor {};
        descriptor.inputWidth = inputSize.width;
        descriptor.inputHeight = inputSize.height;
        descriptor.outputWidth = outputSize.width;
        descriptor.outputHeight = outputSize.height;
        descriptor.colour = current.colourFormat;
        descriptor.motion = motionFormat;
        descriptor.output = outputFormat;
        descriptor.reversedDepth = current.reversedDepth;
        upscaler.emplace(GPU::Device::shared(), descriptor);
        historyValid = false;
    }

    if (!upscaler->isValid())
        return false;

    if (!output || !hasSize(*output, outputSize))
        output = makeOutput(outputSize);

    return output.has_value();
}

bool TemporalUpscaling::upscale(GPU::Frame& frame,
                                const GPU::Texture& colour,
                                const GPU::Texture& depthTarget,
                                const GPU::Texture& motion,
                                float preExposure)
{
    hasResult = false;

    if (isEmpty(inputSize) || !hasSize(colour, inputSize)
        || !hasSize(depthTarget, inputSize) || !depthTarget.hasSampleableDepth()
        || !hasSize(motion, inputSize) || !prepare(motion.format()))
        return false;

    auto inputs = GPU::TemporalUpscaleInputs {.colour = colour,
                                              .depth = depthTarget,
                                              .motion = motion,
                                              .output = *output,
                                              .jitter = jitter,
                                              .motionScale = gBufferMotionScale,
                                              .resetHistory = !historyValid,
                                              .preExposure = preExposure};
    upscaler->encode(frame, inputs);

    historyValid = true;
    hasResult = true;
    return true;
}
} // namespace EACPModels::Blocks
