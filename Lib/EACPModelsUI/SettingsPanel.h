#pragma once

#include <EACPModelsBlocks/Quality/ResolutionSetting.h>

#include <eacp/UI/UI.h>

#include <functional>
#include <string>

// Not named UI, which would clash with eacp::UI in an app using both
// namespaces.
namespace EACPModels::Controls
{
namespace Graphics = eacp::Graphics;
namespace UI = eacp::UI;

// A checkbox row. isOn is asked again on every refresh, so a setting a key
// also changes stays in step.
struct SettingsToggle
{
    std::string name;
    std::function<bool()> isOn = [] { return false; };
    std::function<void(bool)> onChange = [](bool) {};
};

// A "Settings" button and, while open, the panel of rows under it: the render
// resolution, then the app's toggles.
class SettingsPanel final : public UI::Component
{
public:
    explicit SettingsPanel(Blocks::ResolutionSetting& resolutionToShow);

    void addToggle(SettingsToggle toggle);

    void setOpen(bool shouldBeOpen);
    bool isOpen() const;

    // With the list of resolutions down, which needs room below the panel.
    bool isChoosing() const;

    // Shows the settings as they are now.
    void refresh();

    Graphics::Point getWantedSize() const;

    // Where a press belongs to the panel rather than to the view behind it.
    bool covers(Graphics::Point point) const;

    void paint(UI::Graphics& g) override;
    void resized() override;

    UI::Button button {"Settings"};
    UI::ComboBox resolutions;
    UI::Label drawnSize;

private:
    struct ToggleRow
    {
        explicit ToggleRow(SettingsToggle toggleToUse);

        SettingsToggle toggle;
        UI::Checkbox checkbox;
    };

    void showRows();
    Graphics::Rect getBodyBounds() const;

    Blocks::ResolutionSetting& resolution;
    UI::Label title {"Render resolution"};
    Vector<OwningPointer<ToggleRow>> toggles;
    bool open = false;
};
} // namespace EACPModels::Controls
