#include "TemporalAntialiasing.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto historyFormat = GPU::TextureFormat::RGBA16Float;

GPU::Texture makeHistory(int width, int height)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = historyFormat;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

bool hasSize(const GPU::Texture& texture, int width, int height)
{
    return texture.isValid() && texture.width() == width
           && texture.height() == height;
}

// An even average of every frame since the history started, until enough of them
// have added up for a dithered surface's pattern to fade below sight.
float ditheredWeight(float currentWeight, int framesBefore)
{
    constexpr auto settledWeight = 0.03f;
    auto even = 1.f / static_cast<float>(framesBefore + 1);
    return std::max(std::min(currentWeight, settledWeight), even);
}
} // namespace

TemporalAntialiasing::TemporalAntialiasing() = default;
TemporalAntialiasing::~TemporalAntialiasing() = default;
TemporalAntialiasing::TemporalAntialiasing(TemporalAntialiasing&&) noexcept =
    default;
TemporalAntialiasing&
    TemporalAntialiasing::operator=(TemporalAntialiasing&&) noexcept = default;

Vec2 TemporalAntialiasing::beginFrame(int widthToUse,
                                      int heightToUse,
                                      const TemporalSettings& settings)
{
    if (!settings.enabled || widthToUse <= 0 || heightToUse <= 0)
    {
        histories.clear();
        sharpened.reset();
        width = 0;
        height = 0;
        latest = -1;
        resetHistory();
        jitter = {};
        return jitter;
    }

    if (widthToUse != width || heightToUse != height)
    {
        width = widthToUse;
        height = heightToUse;
        resetHistory();
    }

    frameIndex = restarting ? 0 : frameIndex + 1;
    restarting = false;
    jitter = getTemporalJitter(frameIndex, settings.jitterSampleCount);
    return jitter;
}

Vec2 TemporalAntialiasing::getJitter() const
{
    return jitter;
}

int TemporalAntialiasing::getFrameIndex() const
{
    return frameIndex;
}

const GPU::Texture* TemporalAntialiasing::getResult() const
{
    auto* history = getHistory();
    return didSharpen() ? &*sharpened : history;
}

const GPU::Texture* TemporalAntialiasing::getHistory() const
{
    return latest >= 0 && latest < histories.size() ? &histories[latest] : nullptr;
}

bool TemporalAntialiasing::didSharpen() const
{
    return getHistory() != nullptr && sharpenedLatest;
}

bool TemporalAntialiasing::didReadHistory() const
{
    return readHistory;
}

void TemporalAntialiasing::resetHistory()
{
    historyValid = false;
    frameIndex = 0;
    restarting = true;
}

bool TemporalAntialiasing::prepare(int targetWidth, int targetHeight)
{
    if (!program)
    {
        program = makeOwned<TemporalResolveProgram>();
        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(historyFormat);
        descriptor.cullMode = GPU::CullMode::None;
        descriptor.depth = false;
        program->prepare(descriptor);
    }

    if (!program->pipeline().isValid())
        return false;

    auto sized =
        histories.size() == 2
        && std::all_of(histories.begin(),
                       histories.end(),
                       [&](const GPU::Texture& history)
                       { return hasSize(history, targetWidth, targetHeight); });

    if (sized)
        return true;

    histories.clear();
    latest = -1;
    historyValid = false;

    for (int i = 0; i < 2; ++i)
    {
        auto history = makeHistory(targetWidth, targetHeight);

        if (!history.isValid())
        {
            histories.clear();
            return false;
        }

        histories.add(std::move(history));
    }

    return true;
}

bool TemporalAntialiasing::resolve(GPU::Frame& frame,
                                   const GPU::Texture& scene,
                                   const GPU::Texture& motion,
                                   const TemporalSettings& settings)
{
    readHistory = false;
    sharpenedLatest = false;

    if (!settings.enabled || width <= 0 || !hasSize(scene, width, height)
        || !hasSize(motion, width, height) || !prepare(width, height))
    {
        latest = -1;
        return false;
    }

    auto previous = latest;
    auto target = previous == 0 ? 1 : 0;
    auto canReadHistory = historyValid && previous >= 0;

    auto& resolveProgram = *program;
    resolveProgram.currentImage = scene;
    resolveProgram.motionImage = motion;
    resolveProgram.historyImage = canReadHistory ? histories[previous] : scene;
    resolveProgram.texelSize = Vec4 {1.f / static_cast<float>(width),
                                     1.f / static_cast<float>(height),
                                     static_cast<float>(width),
                                     static_cast<float>(height)};
    auto weight = std::clamp(settings.currentWeight, 0.f, 1.f);
    resolveProgram.parameters = Vec4 {weight,
                                      canReadHistory ? 1.f : 0.f,
                                      ditheredWeight(weight, frameIndex),
                                      static_cast<float>(settings.keptDepth)};

    {
        auto descriptor = GPU::RenderPassDescriptor {};
        descriptor.label = "Temporal resolve";
        auto pass = frame.beginPass(histories[target], descriptor);
        pass.draw(resolveProgram);
    }

    latest = target;
    readHistory = canReadHistory;
    historyValid = true;
    sharpenedLatest = settings.sharpness > 0.f
                      && sharpen(frame, histories[target], settings.sharpness);
    return true;
}

bool TemporalAntialiasing::sharpen(GPU::Frame& frame,
                                   const GPU::Texture& resolved,
                                   float sharpness)
{
    if (!sharpenProgram)
    {
        sharpenProgram = makeOwned<TemporalSharpenProgram>();
        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(historyFormat);
        descriptor.cullMode = GPU::CullMode::None;
        descriptor.depth = false;
        sharpenProgram->prepare(descriptor);
    }

    if (!sharpenProgram->pipeline().isValid())
        return false;

    if (!sharpened || !hasSize(*sharpened, width, height))
        sharpened = makeHistory(width, height);

    if (!sharpened->isValid())
        return false;

    auto& sharpen = *sharpenProgram;
    sharpen.image = resolved;
    sharpen.texelSize = Vec4 {1.f / static_cast<float>(width),
                              1.f / static_cast<float>(height),
                              static_cast<float>(width),
                              static_cast<float>(height)};
    sharpen.parameters = Vec4 {std::clamp(sharpness, 0.f, 1.f), 0.f, 0.f, 0.f};

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Temporal sharpen";
    auto pass = frame.beginPass(*sharpened, descriptor);
    pass.draw(sharpen);
    return true;
}
} // namespace EACPModels::Blocks
