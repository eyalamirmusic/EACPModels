#pragma once

#include <EACPModels/Common.h>

#include <eacp/UI/UI.h>

#include <string>

namespace EACPModels::Controls
{
namespace Graphics = eacp::Graphics;

// What a loading screen draws: the title over a slim bar, with the current
// step under it, on a dark backdrop that fades as a whole.
class LoadingPanel final : public eacp::UI::Component
{
public:
    explicit LoadingPanel(std::string titleToShow);

    // The bar glides to reached and then creeps towards next, never past it.
    void showStep(std::string newLabel, float reached, float next);

    // Fills the bar.
    void showComplete();

    void advance(float seconds);

    void setFade(float shown);

    float getShownProgress() const { return progress; }
    const std::string& getLabel() const { return label; }

    void paint(eacp::UI::Graphics& g) override;

private:
    std::string title;
    std::string label;
    float progress = 0.f;
    float target = 0.f;
    float ceiling = 0.f;
    float opacity = 1.f;
};

// Covers the whole view and keeps its presses to itself, but not the focus.
class LoadingHost final : public eacp::UI::HostFor<LoadingPanel>
{
public:
    explicit LoadingHost(const std::string& title);
};
} // namespace EACPModels::Controls
