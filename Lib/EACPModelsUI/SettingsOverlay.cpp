#include "SettingsOverlay.h"

#include <algorithm>
#include <utility>

namespace EACPModels::Controls
{
namespace
{
constexpr auto margin = 12.f;

// The closed button lets the scene through; the open panel's controls and its
// list have to cover what is under them.
UI::Theme overlayTheme(bool open)
{
    auto theme = UI::Theme {};
    theme.set(UI::ThemeKeys::panel, {0.16f, 0.17f, 0.21f, open ? 1.f : 0.5f});
    theme.set(UI::ThemeKeys::outline, {1.f, 1.f, 1.f, 0.2f});
    theme.set(UI::ThemeKeys::dimText, {0.74f, 0.77f, 0.83f, 1.f});
    return theme;
}
} // namespace

SettingsHost::SettingsHost(Blocks::ResolutionSetting& resolution)
    : HostFor(UI::HostOptions {.background = Graphics::Color::transparent()},
              resolution)
    , CoverableOverlay(static_cast<Graphics::View&>(*this))
{
    setTransparent(true);
    setRespectsSafeArea(false);
    setAcceptsFileDrops(false);
}

Graphics::View* SettingsHost::hitTest(const Graphics::Point& point)
{
    return isVisible() && root.covers(point) ? HostFor::hitTest(point) : nullptr;
}

void SettingsHost::mouseDown(const Graphics::MouseEvent& event)
{
    HostFor::mouseDown(event);
    onPanelInput();
}

void SettingsHost::mouseUp(const Graphics::MouseEvent& event)
{
    HostFor::mouseUp(event);
    onPanelInput();
}

void SettingsHost::keyDown(const Graphics::KeyEvent& event)
{
    HostFor::keyDown(event);
    onPanelInput();
}

void SettingsHost::safeAreaInsetsChanged()
{
    HostFor::safeAreaInsetsChanged();
    onPlaceChange();
}

SettingsOverlay::SettingsOverlay(Graphics::View& viewToCover,
                                 Blocks::ResolutionSetting& resolutionToShow)
    : view(viewToCover)
    , resolution(resolutionToShow)
    , host(resolutionToShow)
{
    host.setTheme(overlayTheme(false));
    host.onPanelInput = [this] { panelAnsweredInput(); };
    host.onPlaceChange = [this] { layout(); };
    resolution.onChange = [this] { async.call([this] { resolutionChanged(); }); };
    view.addSubview(host);
    layout();
}

SettingsOverlay::~SettingsOverlay()
{
    resolution.onChange = [] {};
}

void SettingsOverlay::addToggle(SettingsToggle toggle)
{
    host.root.addToggle(std::move(toggle));
    layout();
}

void SettingsOverlay::addToggle(std::string name,
                                std::function<bool()> isOn,
                                std::function<void(bool)> onChange)
{
    addToggle({std::move(name), std::move(isOn), std::move(onChange)});
}

void SettingsOverlay::setOpen(bool shouldBeOpen)
{
    host.root.setOpen(shouldBeOpen);
    layout();
}

bool SettingsOverlay::isOpen() const
{
    return host.root.isOpen();
}

void SettingsOverlay::setVisible(bool shouldBeVisible)
{
    host.setShown(shouldBeVisible);
}

void SettingsOverlay::refresh()
{
    host.root.refresh();
    layout();
}

SettingsHost& SettingsOverlay::getHost()
{
    return host;
}

void SettingsOverlay::resolutionChanged()
{
    refresh();
    onResolutionChange();
    view.repaint();
}

void SettingsOverlay::panelAnsweredInput()
{
    layout();

    if (!host.root.isChoosing())
    {
        host.setFocusedComponent(nullptr);
        view.focus();
    }

    view.repaint();
}

void SettingsOverlay::layout()
{
    if (shownOpen != isOpen())
    {
        shownOpen = isOpen();
        host.setTheme(overlayTheme(shownOpen));
    }

    auto area = view.getLocalBounds();
    auto insets = view.getSafeAreaInsets();
    auto wanted = host.root.getWantedSize();
    auto left = insets.left + margin;
    auto top = insets.top + margin;
    auto bounds =
        Graphics::Rect {left,
                        top,
                        std::clamp(area.w - insets.right - left, 0.f, wanted.x),
                        std::clamp(area.h - insets.bottom - top, 0.f, wanted.y)};

    if (bounds == host.getBounds())
        return;

    // The platform's own resize can come a layout pass later, and the list
    // needs its room at once.
    host.setBounds(bounds);
    host.resized();
}
} // namespace EACPModels::Controls
