#include "CoverableOverlay.h"

namespace EACPModels::Controls
{
CoverableOverlay::CoverableOverlay(eacp::Graphics::View& overlayView)
    : view(overlayView)
{
}

void CoverableOverlay::setShown(bool shouldBeShown)
{
    shown = shouldBeShown;
    applyVisibility();
}

void CoverableOverlay::setCovered(bool shouldBeCovered)
{
    covered = shouldBeCovered;
    applyVisibility();
}

void CoverableOverlay::applyVisibility()
{
    view.setVisible(shown && !covered);
}

void setOverlaysCovered(eacp::Graphics::View& parent, bool shouldBeCovered)
{
    for (auto* subview: parent.getSubviews())
        if (auto* overlay = dynamic_cast<CoverableOverlay*>(subview))
            overlay->setCovered(shouldBeCovered);
}
} // namespace EACPModels::Controls
