#include "ResolutionSetting.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace Strings = eacp::Strings;

namespace
{
constexpr auto sameScaleTolerance = 0.005f;

std::string percent(float scale)
{
    return Strings::format("{}%", static_cast<int>(std::lround(scale * 100.f)));
}

Vector<RenderResolutionChoice> makeChoices()
{
    auto choices = Vector<RenderResolutionChoice> {};
    choices.add({"Auto", std::nullopt});

    for (auto scale: {1.f, 0.75f, 2.f / 3.f, 0.5f})
        choices.add({percent(scale), scale});

    return choices;
}
} // namespace

const Vector<RenderResolutionChoice>& renderResolutionChoices()
{
    static const auto choices = makeChoices();
    return choices;
}

ResolutionSetting::ResolutionSetting(double pixelBudgetToUse)
    : pixelBudget(pixelBudgetToUse)
{
}

void ResolutionSetting::setPixelBudget(double pixels)
{
    pixelBudget = pixels;
}

void ResolutionSetting::setPixelBudget(int width, int height)
{
    setPixelBudget(static_cast<double>(width) * height);
}

double ResolutionSetting::getPixelBudget() const
{
    return pixelBudget;
}

void ResolutionSetting::setAuto()
{
    setFixedScale(std::nullopt);
}

void ResolutionSetting::setFixedScale(std::optional<float> scale)
{
    if (scale)
        scale = clampRenderScale(*scale);

    if (scale == fixedScale)
        return;

    fixedScale = scale;
    onChange();
}

const std::optional<float>& ResolutionSetting::getFixedScale() const
{
    return fixedScale;
}

bool ResolutionSetting::isAuto() const
{
    return !fixedScale.has_value();
}

void ResolutionSetting::choose(int index)
{
    const auto& choices = renderResolutionChoices();

    if (index >= 0 && index < choices.size())
        setFixedScale(choices[index].scale);
}

int ResolutionSetting::choiceIndex() const
{
    const auto& choices = renderResolutionChoices();

    for (auto index = 0; index < choices.size(); ++index)
    {
        const auto& scale = choices[index].scale;

        if (isAuto() ? !scale.has_value()
                     : scale && std::abs(*scale - *fixedScale) < sameScaleTolerance)
            return index;
    }

    return -1;
}

void ResolutionSetting::cycle()
{
    for (const auto& choice: renderResolutionChoices())
        if (choice.scale
            && (isAuto() || *choice.scale < *fixedScale - sameScaleTolerance))
            return setFixedScale(choice.scale);

    setAuto();
}

void ResolutionSetting::setAutoShare(float share)
{
    autoShare = std::clamp(share, 0.f, 1.f);
}

float ResolutionSetting::getAutoShare() const
{
    return autoShare;
}

float ResolutionSetting::autoScaleFor(const UpscaleSize& outputSize,
                                      float share) const
{
    auto whole = getRenderScaleForPixelBudget(
        outputSize.width, outputSize.height, pixelBudget);
    return std::max(whole * share, std::min(whole, lowestSharedScale));
}

float ResolutionSetting::scaleFor(const UpscaleSize& outputSize) const
{
    return fixedScale.value_or(autoScaleFor(outputSize, autoShare));
}

bool ResolutionSetting::upscales() const
{
    return clampRenderScale(scaleFor(output)) < maximumRenderScale;
}

float ResolutionSetting::update(eacp::Graphics::Point outputPixels)
{
    auto size = UpscaleSize {static_cast<int>(outputPixels.x),
                             static_cast<int>(outputPixels.y)};
    auto scale = scaleFor(size);

    if (size != output || scale != drawnScale)
    {
        output = size;
        drawnScale = scale;
        onChange();
    }

    return scale;
}

const UpscaleSize& ResolutionSetting::getOutputSize() const
{
    return output;
}

UpscaleSize ResolutionSetting::getInputSize() const
{
    return getUpscaleInputSize(output, drawnScale);
}

std::string ResolutionSetting::modeName() const
{
    return isAuto() ? std::string {"Auto"} : percent(*fixedScale);
}

std::string ResolutionSetting::describeDrawnSize() const
{
    if (output == UpscaleSize {})
        return {};

    auto input = getInputSize();
    return Strings::format(
        "{}x{} ({})", input.width, input.height, percent(drawnScale));
}

std::string ResolutionSetting::describe() const
{
    auto drawn = describeDrawnSize();
    return drawn.empty() ? modeName() : modeName() + ": " + drawn;
}
} // namespace EACPModels::Blocks
