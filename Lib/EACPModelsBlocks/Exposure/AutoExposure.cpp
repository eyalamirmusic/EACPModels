#include "AutoExposure.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto luminanceLevelFormat = GPU::TextureFormat::RGBA16Float;
constexpr auto adaptedFormat = GPU::TextureFormat::R32Float;

GPU::Texture makeTarget(int size, GPU::TextureFormat format)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size;
    descriptor.height = size;
    descriptor.format = format;
    descriptor.renderTarget = true;
    return GPU::Device::shared().makeTexture(descriptor, nullptr);
}

template <typename Program>
OwningPointer<Program> makePrepared(GPU::TextureFormat format)
{
    auto program = makeOwned<Program>();
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(format);
    descriptor.cullMode = GPU::CullMode::None;
    descriptor.depth = false;
    program->prepare(descriptor);
    return program;
}

Vec2 texelOf(int size)
{
    auto texel = 1.f / static_cast<float>(size);
    return {texel, texel};
}

void drawInto(GPU::Frame& frame,
              const GPU::Texture& target,
              GPU::ShaderProgram& program,
              std::string_view label)
{
    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = label;
    auto pass = frame.beginPass(target, descriptor);
    pass.draw(program);
}
} // namespace

AutoExposure::AutoExposure() = default;
AutoExposure::~AutoExposure() = default;
AutoExposure::AutoExposure(AutoExposure&&) noexcept = default;
AutoExposure& AutoExposure::operator=(AutoExposure&&) noexcept = default;

bool AutoExposure::hasResult() const
{
    return rendered && latest >= 0 && latest < adapted.size();
}

const GPU::Texture* AutoExposure::getResult() const
{
    return hasResult() ? &adapted[latest] : nullptr;
}

int AutoExposure::getNumLevels() const
{
    return levels.size();
}

void AutoExposure::resetHistory()
{
    historyValid = false;
}

void AutoExposure::setUniforms(ExposureUniforms& uniforms,
                               float manualExposure,
                               const GPU::Texture& fallback,
                               const AutoExposureSettings& settings) const
{
    if (const auto* result = getResult(); result != nullptr && settings.enabled)
        uniforms.setAdapted(manualExposure, std::max(settings.key, 0.f), *result);
    else
        uniforms.setManual(manualExposure, fallback);
}

bool AutoExposure::prepare()
{
    if (!measureProgram)
    {
        measureProgram = makePrepared<LuminanceMeasureProgram>(luminanceLevelFormat);
        reduceProgram = makePrepared<LuminanceReduceProgram>(luminanceLevelFormat);
        adaptProgram = makePrepared<ExposureAdaptProgram>(adaptedFormat);
    }

    auto programsValid = measureProgram->pipeline().isValid()
                         && reduceProgram->pipeline().isValid()
                         && adaptProgram->pipeline().isValid();

    if (!programsValid)
        return false;

    if (!levels.empty() && adapted.size() == 2)
        return true;

    levels.clear();
    adapted.clear();
    latest = -1;
    historyValid = false;

    for (auto size = luminanceMeasureSize; size >= 1; size /= luminanceReduction)
    {
        auto level = makeTarget(size, luminanceLevelFormat);

        if (!level.isValid())
        {
            levels.clear();
            return false;
        }

        levels.add(std::move(level));
    }

    for (int i = 0; i < 2; ++i)
    {
        auto target = makeTarget(1, adaptedFormat);

        if (!target.isValid())
        {
            levels.clear();
            adapted.clear();
            return false;
        }

        adapted.add(std::move(target));
    }

    return true;
}

bool AutoExposure::render(GPU::Frame& frame,
                          const GPU::Texture& scene,
                          const AutoExposureSettings& settings)
{
    rendered = false;

    if (!settings.enabled)
    {
        levels.clear();
        adapted.clear();
        latest = -1;
        historyValid = false;
        return false;
    }

    if (!scene.isValid() || scene.width() <= 0 || scene.height() <= 0 || !prepare())
        return false;

    measure(frame, scene, settings);
    adapt(frame, settings);
    rendered = true;
    return true;
}

void AutoExposure::measure(GPU::Frame& frame,
                           const GPU::Texture& scene,
                           const AutoExposureSettings& settings)
{
    auto low = std::max(settings.minLuminance, 1e-6f);
    auto high = std::max(settings.maxLuminance, low);

    auto& first = *measureProgram;
    first.source = scene;
    first.targetTexelSize = texelOf(levels[0].width());
    first.logRange = Vec2 {std::log2(low), std::log2(high)};
    drawInto(frame, levels[0], first, "Luminance measure");

    auto& reduce = *reduceProgram;

    for (int i = 1; i < levels.size(); ++i)
    {
        reduce.source = levels[i - 1];
        reduce.targetTexelSize = texelOf(levels[i].width());
        drawInto(frame, levels[i], reduce, "Luminance reduce");
    }
}

void AutoExposure::adapt(GPU::Frame& frame, const AutoExposureSettings& settings)
{
    auto previous = latest;
    auto target = previous == 0 ? 1 : 0;
    auto canAdapt = historyValid && previous >= 0;

    auto& program = *adaptProgram;
    program.measured = levels[levels.size() - 1];
    program.previous = canAdapt ? adapted[previous] : adapted[target == 0 ? 1 : 0];
    program.parameters =
        Vec4 {getAdaptationShare(settings.brighteningSpeed, settings.deltaSeconds),
              getAdaptationShare(settings.darkeningSpeed, settings.deltaSeconds),
              canAdapt ? 1.f : 0.f,
              0.f};
    drawInto(frame, adapted[target], program, "Exposure adapt");

    latest = target;
    historyValid = true;
}
} // namespace EACPModels::Blocks
