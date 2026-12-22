#include "SettingsPanel.h"

#include <algorithm>
#include <utility>

namespace EACPModels::Controls
{
namespace
{
constexpr auto buttonWidth = 84.f;
constexpr auto bodyWidth = 236.f;
constexpr auto bodyGap = 6.f;
constexpr auto padding = 12.f;
constexpr auto labelHeight = 20.f;
constexpr auto rowGap = 6.f;
constexpr auto bodyCorner = 8.f;
constexpr auto popupRowHeight = 30.f;
constexpr auto popupMargin = 12.f;
constexpr auto bodyColour = Graphics::Color {0.08f, 0.09f, 0.12f, 0.86f};

float controlHeight()
{
    return Graphics::primaryPointerIsTouch() ? 44.f : 28.f;
}

float popupHeight()
{
    return static_cast<float>(Blocks::renderResolutionChoices().size())
               * popupRowHeight
           + popupMargin;
}
} // namespace

SettingsPanel::ToggleRow::ToggleRow(SettingsToggle toggleToUse)
    : toggle(std::move(toggleToUse))
    , checkbox(toggle.name)
{
    checkbox.onChange = [this](bool on) { toggle.onChange(on); };
}

SettingsPanel::SettingsPanel(Blocks::ResolutionSetting& resolutionToShow)
    : resolution(resolutionToShow)
{
    for (const auto& choice: Blocks::renderResolutionChoices())
        resolutions.addItem(choice.name);

    resolutions.onChange = [this](int index) { resolution.choose(index); };
    button.onClick = [this] { setOpen(!open); };
    drawnSize.setThemeColour(UI::ThemeKeys::dimText);

    addChildren({button, title, resolutions, drawnSize});
    showRows();
    refresh();
}

void SettingsPanel::addToggle(SettingsToggle toggle)
{
    auto row = makeOwned<ToggleRow>(std::move(toggle));

    addChildComponent(row->checkbox);
    toggles.add(std::move(row));
    showRows();
    refresh();
    resized();
}

void SettingsPanel::showRows()
{
    title.setVisible(open);
    resolutions.setVisible(open);
    drawnSize.setVisible(open);

    for (auto& row: toggles)
        row->checkbox.setVisible(open);
}

void SettingsPanel::setOpen(bool shouldBeOpen)
{
    if (open == shouldBeOpen)
        return;

    open = shouldBeOpen;
    resolutions.hidePopup();
    showRows();
    refresh();
    repaint();
}

bool SettingsPanel::isOpen() const
{
    return open;
}

bool SettingsPanel::isChoosing() const
{
    return resolutions.isPopupOpen();
}

void SettingsPanel::refresh()
{
    resolutions.setPlaceholder(resolution.modeName());
    resolutions.setSelectedIndex(resolution.choiceIndex());
    drawnSize.setText("Drawing " + resolution.describeDrawnSize());

    for (auto& row: toggles)
        row->checkbox.setChecked(row->toggle.isOn());
}

Graphics::Rect SettingsPanel::getBodyBounds() const
{
    if (!open)
        return {};

    auto rows = controlHeight() + rowGap;
    auto height = padding * 2.f + labelHeight * 2.f + rowGap + rows
                  + rows * static_cast<float>(toggles.size());
    return {0.f, controlHeight() + bodyGap, bodyWidth, height};
}

Graphics::Point SettingsPanel::getWantedSize() const
{
    if (!open)
        return {buttonWidth, controlHeight()};

    auto bottom = getBodyBounds().bottom();

    if (isChoosing())
        bottom = std::max(bottom, resolutions.getBounds().bottom() + popupHeight());

    return {bodyWidth, bottom};
}

bool SettingsPanel::covers(Graphics::Point point) const
{
    return isChoosing() || button.getBounds().contains(point)
           || (open && getBodyBounds().contains(point));
}

void SettingsPanel::paint(UI::Graphics& g)
{
    if (!open)
        return;

    auto body = getBodyBounds();
    g.setColour(bodyColour);
    g.fillRoundedRect(body, bodyCorner);
    g.setColour(getHostTheme().get(UI::ThemeKeys::outline));
    g.drawRoundedRect(body, bodyCorner);
}

void SettingsPanel::resized()
{
    button.setBounds({0.f, 0.f, buttonWidth, controlHeight()});

    auto left = padding;
    auto width = bodyWidth - padding * 2.f;
    auto y = controlHeight() + bodyGap + padding;

    title.setBounds({left, y, width, labelHeight});
    y += labelHeight + rowGap;
    resolutions.setBounds({left, y, width, controlHeight()});
    resolutions.resized();
    y += controlHeight() + rowGap;
    drawnSize.setBounds({left, y, width, labelHeight});
    y += labelHeight;

    for (auto& row: toggles)
    {
        y += rowGap;
        row->checkbox.setBounds({left, y, width, controlHeight()});
        y += controlHeight();
    }
}
} // namespace EACPModels::Controls
