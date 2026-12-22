#pragma once

#include <EACPModelsBlocks/Quality/ResolutionSetting.h>

#include <eacp/Core/Threads/AsyncScope.h>
#include <eacp/Graphics/Graphics.h>

#include <functional>
#include <string>

namespace EACPModels::Controls
{
namespace Graphics = eacp::Graphics;

// SettingsOverlay where eacp has no text to draw the panel with: nothing on
// screen, but a key that changes the resolution still redraws the view.
class SettingsOverlay
{
public:
    SettingsOverlay(Graphics::View& viewToCover,
                    Blocks::ResolutionSetting& resolutionToShow);
    ~SettingsOverlay();

    SettingsOverlay(const SettingsOverlay&) = delete;
    SettingsOverlay& operator=(const SettingsOverlay&) = delete;

    void addToggle(std::string name,
                   std::function<bool()> isOn,
                   std::function<void(bool)> onChange);

    void setOpen(bool shouldBeOpen);
    bool isOpen() const;
    void setVisible(bool shouldBeVisible);
    void refresh();

    std::function<void()> onResolutionChange = [] {};

private:
    Graphics::View& view;
    Blocks::ResolutionSetting& resolution;
    eacp::Threads::AsyncScope async;
};
} // namespace EACPModels::Controls
