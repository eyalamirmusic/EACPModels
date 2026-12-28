#pragma once

#include "CoverableOverlay.h"
#include "SettingsPanel.h"

#include <eacp/Core/Threads/AsyncScope.h>

#include <functional>
#include <string>

namespace EACPModels::Controls
{
// The transparent view the panel is drawn in. Presses beside the panel go to
// the view behind it, and once one on the panel is answered the keyboard goes
// back to that view.
class SettingsHost final
    : public UI::HostFor<SettingsPanel>
    , public CoverableOverlay
{
public:
    explicit SettingsHost(Blocks::ResolutionSetting& resolution);

    std::function<void()> onPanelInput = [] {};
    std::function<void()> onPlaceChange = [] {};

    Graphics::View* hitTest(const Graphics::Point& point) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseUp(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;
    void safeAreaInsetsChanged() override;
};

// An on-screen "Settings" button in the top left corner of a view that draws
// with a RenderResolution (or the blocks' ResolutionSetting), opening a panel that sets it. Declared after the
// resolution, and made in the view's constructor:
//
//     RenderResolution resolution;
//     Controls::SettingsOverlay overlay {*this, resolution};
//
// It follows the resolution, the view's size and its safe area by itself. An
// app calls refresh() after a key changes something a toggle shows.
// renderStill leaves it out unless StillSettings::withControls; hide it to
// time a window.
class SettingsOverlay
{
public:
    SettingsOverlay(Graphics::View& viewToCover,
                    Blocks::ResolutionSetting& resolutionToShow);
    ~SettingsOverlay();

    SettingsOverlay(const SettingsOverlay&) = delete;
    SettingsOverlay& operator=(const SettingsOverlay&) = delete;

    void addToggle(SettingsToggle toggle);
    void addToggle(std::string name,
                   std::function<bool()> isOn,
                   std::function<void(bool)> onChange);

    void setOpen(bool shouldBeOpen);
    bool isOpen() const;

    void setVisible(bool shouldBeVisible);

    void refresh();

    // The mode, or the size drawn at, changed; the view is redrawn after it.
    // Never called with a frame open, so a view that draws on demand sets
    // here whether it draws continuously (RenderResolution::upscales).
    std::function<void()> onResolutionChange = [] {};

    SettingsHost& getHost();

private:
    void resolutionChanged();
    void panelAnsweredInput();
    void layout();

    Graphics::View& view;
    Blocks::ResolutionSetting& resolution;
    SettingsHost host;
    bool shownOpen = false;
    eacp::Threads::AsyncScope async;
};
} // namespace EACPModels::Controls
