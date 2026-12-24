#include "MotionBlur.h"

#include "../Textures/TargetSizes.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto blurFormat = GPU::TextureFormat::RGBA16Float;

template <typename Program>
void prepareProgram(OwningPointer<Program>& program)
{
    if (program)
        return;

    program = makeOwned<Program>();
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(blurFormat);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    program->prepare(descriptor);
}

void keepTarget(std::optional<GPU::Texture>& texture, int width, int height)
{
    if (hasSize(texture, width, height))
        return;

    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = blurFormat;
    descriptor.renderTarget = true;
    texture = GPU::Device::shared().makeTexture(descriptor, nullptr);
}

template <typename Program>
void drawInto(GPU::Frame& frame,
              const GPU::Texture& texture,
              Program& program,
              const char* label)
{
    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = label;
    auto pass = frame.beginPass(texture, descriptor);
    pass.draw(program);
}
} // namespace

MotionBlur::MotionBlur() = default;
MotionBlur::~MotionBlur() = default;
MotionBlur::MotionBlur(MotionBlur&&) noexcept = default;
MotionBlur& MotionBlur::operator=(MotionBlur&&) noexcept = default;

bool MotionBlur::prepare(int width, int height, int tileSize)
{
    prepareProgram(rowProgram);
    prepareProgram(tileProgram);
    prepareProgram(gatherProgram);

    if (!rowProgram->pipeline().isValid() || !tileProgram->pipeline().isValid()
        || !gatherProgram->pipeline().isValid())
        return false;

    auto tilesAcross = motionBlurTileCount(width, tileSize);
    keepTarget(rowTarget, tilesAcross, height);
    keepTarget(tileTarget, tilesAcross, motionBlurTileCount(height, tileSize));
    keepTarget(target, width, height);
    return rowTarget->isValid() && tileTarget->isValid() && target->isValid();
}

bool MotionBlur::render(GPU::Frame& frame,
                        const GPU::Texture& scene,
                        const GPU::Texture& motion,
                        const MotionBlurSettings& settings)
{
    hasResult = false;

    auto width = scene.width();
    auto height = scene.height();
    auto tileSize = motionBlurTileSize(settings);

    if (!settings.enabled || width <= 0 || height <= 0 || !motion.isValid()
        || !prepare(width, height, tileSize))
        return false;

    auto imageSize = Vec4 {1.f / static_cast<float>(width),
                           1.f / static_cast<float>(height),
                           static_cast<float>(width),
                           static_cast<float>(height)};
    auto streak = Vec4 {std::max(settings.shutterFraction, 0.f),
                        std::max(settings.maxLengthPixels, 0.f),
                        static_cast<float>(tileSize),
                        static_cast<float>(motionBlurSampleCount(settings))};

    rowProgram->motionImage = motion;
    rowProgram->image = imageSize;
    rowProgram->streak = streak;
    drawInto(frame, *rowTarget, *rowProgram, "Motion blur rows");

    tileProgram->rowImage = *rowTarget;
    tileProgram->rows = Vec4 {1.f / static_cast<float>(rowTarget->width()),
                              1.f / static_cast<float>(height),
                              static_cast<float>(tileSize),
                              static_cast<float>(height)};
    drawInto(frame, *tileTarget, *tileProgram, "Motion blur tiles");

    gatherProgram->sceneImage = scene;
    gatherProgram->motionImage = motion;
    gatherProgram->tileImage = *tileTarget;
    gatherProgram->image = imageSize;
    gatherProgram->streak = streak;
    gatherProgram->tiles = Vec4 {static_cast<float>(tileTarget->width()),
                                 static_cast<float>(tileTarget->height()),
                                 std::max(settings.depthSoftness, 0.f),
                                 0.f};
    drawInto(frame, *target, *gatherProgram, "Motion blur");

    hasResult = true;
    return true;
}

const GPU::Texture* MotionBlur::getResult() const
{
    return hasResult && target.has_value() ? &*target : nullptr;
}

const GPU::Texture* MotionBlur::getTiles() const
{
    return hasResult && tileTarget.has_value() ? &*tileTarget : nullptr;
}
} // namespace EACPModels::Blocks
