#include "HiddenSettingsOverlay.h"

namespace EACPModels::Controls
{
SettingsOverlay::SettingsOverlay(Graphics::View& viewToCover,
                                 Blocks::ResolutionSetting& resolutionToShow)
    : view(viewToCover)
    , resolution(resolutionToShow)
{
    resolution.onChange = [this]
    {
        async.call(
            [this]
            {
                onResolutionChange();
                view.repaint();
            });
    };
}

SettingsOverlay::~SettingsOverlay()
{
    resolution.onChange = [] {};
}

void SettingsOverlay::addToggle(std::string,
                                std::function<bool()>,
                                std::function<void(bool)>)
{
}

void SettingsOverlay::setOpen(bool) {}

bool SettingsOverlay::isOpen() const
{
    return false;
}

void SettingsOverlay::setVisible(bool) {}

void SettingsOverlay::refresh() {}
} // namespace EACPModels::Controls
