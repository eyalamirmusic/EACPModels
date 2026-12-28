#include "LoadingPanel.h"

#include "LoadingScreen.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels::Controls
{
namespace
{
constexpr auto loadingTitleColour = Graphics::Color {0.93f, 0.945f, 0.97f, 1.f};
constexpr auto loadingLabelColour = Graphics::Color {0.58f, 0.62f, 0.7f, 1.f};
constexpr auto loadingTrackColour = Graphics::Color {1.f, 1.f, 1.f, 0.1f};
constexpr auto loadingBarColour = Graphics::Color {0.55f, 0.71f, 1.f, 1.f};

constexpr auto loadingSideMargin = 32.f;
constexpr auto widestBar = 340.f;
constexpr auto barHeight = 4.f;
constexpr auto largestTitle = 30.f;
constexpr auto smallestTitle = 16.f;
constexpr auto titleGap = 26.f;
constexpr auto labelGap = 18.f;
constexpr auto labelSize = 13.f;
constexpr auto labelRow = 20.f;

// The shares of what is left that the bar covers in a second, on its way to
// what is done and past it.
constexpr auto glideRate = 9.f;
constexpr auto creepRate = 0.7f;
constexpr auto creepReach = 0.85f;

Graphics::Color faded(Graphics::Color colour, float opacity)
{
    colour.a *= opacity;
    return colour;
}

float approach(float from, float to, float rate, float seconds)
{
    return from + (to - from) * (1.f - std::exp(-rate * seconds));
}
} // namespace

LoadingPanel::LoadingPanel(std::string titleToShow)
    : title(std::move(titleToShow))
{
}

void LoadingPanel::showStep(std::string newLabel, float reached, float next)
{
    label = std::move(newLabel);
    target = std::max(target, reached);
    ceiling = std::max(target, std::lerp(reached, next, creepReach));
    repaint();
}

void LoadingPanel::showComplete()
{
    target = 1.f;
    ceiling = 1.f;
    progress = 1.f;
    repaint();
}

void LoadingPanel::advance(float seconds)
{
    progress = progress < target ? approach(progress, target, glideRate, seconds)
                                 : progress;
    progress = std::max(progress, approach(progress, ceiling, creepRate, seconds));
    repaint();
}

void LoadingPanel::setFade(float shown)
{
    opacity = std::clamp(shown, 0.f, 1.f);
    repaint();
}

void LoadingPanel::paint(eacp::UI::Graphics& g)
{
    auto area = getLocalBounds();
    g.setColour(faded(loadingBackground, opacity));
    g.fillRect(area);

    auto width = std::clamp(area.w - loadingSideMargin * 2.f, 0.f, widestBar);
    auto bar =
        Graphics::Rect {(area.w - width) * 0.5f, area.h * 0.5f, width, barHeight};

    auto room = std::max(area.w - loadingSideMargin * 2.f, 1.f);
    g.setFontSize(largestTitle);
    auto titleSize =
        std::clamp(largestTitle * room / std::max(g.measureText(title), 1.f),
                   smallestTitle,
                   largestTitle);
    auto titleRow = titleSize * 1.4f;
    g.setFontSize(titleSize);
    g.setColour(faded(loadingTitleColour, opacity));
    g.drawText(title,
               {0.f, bar.y - titleGap - titleRow, area.w, titleRow},
               eacp::UI::Justification::Centred);

    g.setColour(faded(loadingTrackColour, opacity));
    g.fillRoundedRect(bar, barHeight * 0.5f);

    auto filled = bar;
    filled.w = std::min(std::max(bar.w * progress, barHeight), bar.w);
    g.setColour(faded(loadingBarColour, opacity));
    g.fillRoundedRect(filled, barHeight * 0.5f);

    g.setFontSize(labelSize);
    g.setColour(faded(loadingLabelColour, opacity));
    g.drawText(label,
               {0.f, bar.y + barHeight + labelGap, area.w, labelRow},
               eacp::UI::Justification::Centred);
}

LoadingHost::LoadingHost(const std::string& title)
    : HostFor(eacp::UI::HostOptions {.background = Graphics::Color::transparent()},
              title)
{
    setTransparent(true);
    setRespectsSafeArea(false);
    setAcceptsFileDrops(false);
    setGrabsFocusOnMouseDown(false);
    setHandlesMouseEvents(true);
    setHandlesTouchEvents(true);
}
} // namespace EACPModels::Controls
