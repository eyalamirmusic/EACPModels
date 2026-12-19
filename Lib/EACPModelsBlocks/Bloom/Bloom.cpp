#include "Bloom.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto bloomLevelFormat = GPU::TextureFormat::RGBA16Float;

GPU::Texture makeLevel(const BloomLevelSize& size)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size.width;
    descriptor.height = size.height;
    descriptor.format = bloomLevelFormat;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

template <typename Program>
OwningPointer<Program> makePrepared(GPU::BlendMode blendMode)
{
    auto program = makeOwned<Program>();
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(bloomLevelFormat);
    descriptor.sampleCount = 1;
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    descriptor.blendMode = blendMode;
    program->prepare(descriptor);
    return program;
}

Vec2 texelOf(int width, int height)
{
    return {1.f / static_cast<float>(width), 1.f / static_cast<float>(height)};
}

Vec2 texelOf(const BloomLevelSize& size)
{
    return texelOf(size.width, size.height);
}

GPU::RenderPass beginLevelPass(GPU::Frame& frame,
                               const GPU::Texture& level,
                               bool clear,
                               std::string_view label)
{
    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.clear = clear;
    descriptor.label = label;
    return frame.beginPass(level, descriptor);
}
} // namespace

Bloom::Bloom() = default;
Bloom::~Bloom() = default;
Bloom::Bloom(Bloom&&) noexcept = default;
Bloom& Bloom::operator=(Bloom&&) noexcept = default;

bool Bloom::hasResult() const
{
    return rendered && !levels.empty();
}

const GPU::Texture* Bloom::getResult() const
{
    return hasResult() ? &levels[0] : nullptr;
}

float Bloom::getResultScale() const
{
    return levels.empty() ? 0.f : 1.f / static_cast<float>(levels.size());
}

int Bloom::getNumLevels() const
{
    return levels.size();
}

const Vector<BloomLevelSize>& Bloom::getLevelSizes() const
{
    return sizes;
}

void Bloom::setComposite(BloomCompositeUniforms& composite, float intensity) const
{
    if (!hasResult())
        return;

    auto targetTexel = texelOf(sceneWidth, sceneHeight);
    composite.image = levels[0];
    composite.parameters = Vec4 {
        std::max(intensity, 0.f), getResultScale(), targetTexel.x, targetTexel.y};
}

bool Bloom::prepare(int width, int height, int mipCount)
{
    if (!downsample)
    {
        downsample = makePrepared<BloomDownsampleProgram>(GPU::BlendMode::None);
        upsample = makePrepared<BloomUpsampleProgram>(GPU::BlendMode::Additive);
    }

    if (!downsample->pipeline().isValid() || !upsample->pipeline().isValid())
        return false;

    auto wanted = getBloomChainSizes(width, height, mipCount);

    if (wanted == sizes && levels.size() == sizes.size())
        return !levels.empty();

    sizes = wanted;
    levels.clear();

    for (const auto& size: sizes)
    {
        auto level = makeLevel(size);

        if (!level.isValid())
        {
            levels.clear();
            return false;
        }

        levels.add(std::move(level));
    }

    return !levels.empty();
}

bool Bloom::render(GPU::Frame& frame,
                   const GPU::Texture& scene,
                   const BloomSettings& settings)
{
    rendered = false;

    if (!settings.enabled)
    {
        sizes.clear();
        levels.clear();
        return false;
    }

    if (!scene.isValid()
        || !prepare(scene.width(), scene.height(), settings.mipCount))
        return false;

    sceneWidth = scene.width();
    sceneHeight = scene.height();
    downsampleChain(frame, scene, settings);
    upsampleChain(frame, settings);
    rendered = true;
    return true;
}

void Bloom::downsampleChain(GPU::Frame& frame,
                            const GPU::Texture& scene,
                            const BloomSettings& settings)
{
    auto& program = *downsample;

    for (int i = 0; i < levels.size(); ++i)
    {
        auto isFirst = i == 0;
        const auto& source = isFirst ? scene : levels[i - 1];

        program.source = source;
        program.sourceTexelSize = texelOf(source.width(), source.height());
        program.targetTexelSize = texelOf(sizes[i]);
        program.karisAverage = isFirst ? 1.f : 0.f;
        program.threshold =
            isFirst ? getBloomThresholdCurve(settings.threshold, settings.softKnee)
                    : Vec4 {};

        auto pass = beginLevelPass(frame, levels[i], true, "Bloom downsample");
        pass.draw(program);
    }
}

void Bloom::upsampleChain(GPU::Frame& frame, const BloomSettings& settings)
{
    auto& program = *upsample;
    program.radius = std::max(settings.radius, 0.f);

    for (int i = levels.size() - 1; i > 0; --i)
    {
        program.source = levels[i];
        program.sourceTexelSize = texelOf(sizes[i]);
        program.targetTexelSize = texelOf(sizes[i - 1]);

        auto pass = beginLevelPass(frame, levels[i - 1], false, "Bloom upsample");
        pass.draw(program);
    }
}
} // namespace EACPModels::Blocks
