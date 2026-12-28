#pragma once

#include <eacp/Graphics/Graphics.h>

namespace EACPModels::Controls
{
// What a view drawn over the scene also derives from, passing itself, to stay
// off the screen while a loading screen covers it: Wayland stacks views in the
// order their surfaces appeared, whatever the order of the subviews. Its owner
// calls setShown() rather than setVisible(), at any time.
class CoverableOverlay
{
public:
    explicit CoverableOverlay(eacp::Graphics::View& overlayView);
    virtual ~CoverableOverlay() = default;

    CoverableOverlay(const CoverableOverlay&) = delete;
    CoverableOverlay& operator=(const CoverableOverlay&) = delete;

    void setShown(bool shouldBeShown);
    void setCovered(bool shouldBeCovered);

private:
    void applyVisibility();

    eacp::Graphics::View& view;
    bool shown = true;
    bool covered = false;
};

// Every such subview of the view.
void setOverlaysCovered(eacp::Graphics::View& parent, bool shouldBeCovered);
} // namespace EACPModels::Controls
