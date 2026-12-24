#pragma once

#include "../Temporal/TemporalUpscaling.h"

#include <functional>
#include <optional>
#include <string>

namespace EACPModels::Blocks
{
// One of the resolutions a person picks between. No scale is Auto.
struct RenderResolutionChoice
{
    std::string name;
    std::optional<float> scale;
};

// Auto, 100%, 75%, 67% and 50%.
const Vector<RenderResolutionChoice>& renderResolutionChoices();

// How many of the output's pixels a view draws before upscaling fills the
// rest: a fixed scale, or Auto, which keeps the frame within a pixel budget.
// A view draws each frame at the scale update() gives, through
// TemporalUpscaling or a ScaledTarget, and a key or a menu changes it.
class ResolutionSetting
{
public:
    // Auto, within the budget.
    explicit ResolutionSetting(double pixelBudgetToUse = defaultRenderPixelBudget);

    // What Auto draws at most; a heavy scene asks for fewer pixels.
    void setPixelBudget(double pixels);
    void setPixelBudget(int width, int height);
    double getPixelBudget() const;

    void setAuto();
    void setFixedScale(std::optional<float> scale);
    const std::optional<float>& getFixedScale() const;
    bool isAuto() const;

    // Indices into renderResolutionChoices(); -1 for a fixed scale it does
    // not list.
    void choose(int index);
    int choiceIndex() const;

    // The next choice down, and Auto after the last.
    void cycle();

    // How much of the scale the budget allows Auto draws at, for quality that
    // follows the frame rate; 1 is all of it. It never takes a scale below
    // lowestSharedScale, the most an upscaler makes up for.
    static constexpr auto lowestSharedScale = 1.f / 3.f;
    void setAutoShare(float share);
    float getAutoShare() const;
    float autoScaleFor(const UpscaleSize& output, float share) const;

    float scaleFor(const UpscaleSize& output) const;

    // Draws fewer pixels than the last output held. With temporal upscaling
    // the picture then settles over several frames, so a view that draws on
    // demand draws continuously meanwhile.
    bool upscales() const;

    // The scale to draw a frame of outputPixels at, remembered as what is
    // drawn.
    float update(eacp::Graphics::Point outputPixels);

    // What the last update() was for, and what it draws.
    const UpscaleSize& getOutputSize() const;
    UpscaleSize getInputSize() const;

    // "Auto", or "75%".
    std::string modeName() const;

    // "1707x960 (67%)", empty before the first update().
    std::string describeDrawnSize() const;

    // "Auto: 1707x960 (67%)".
    std::string describe() const;

    // The mode, or the size or scale update() gives, changed. update() calls
    // it with a frame open, so a listener defers its work.
    std::function<void()> onChange = [] {};

private:
    double pixelBudget;
    std::optional<float> fixedScale;
    float autoShare = 1.f;
    UpscaleSize output;
    float drawnScale = maximumRenderScale;
};
} // namespace EACPModels::Blocks
