#pragma once

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/Graphics/Graphics.h>

#include <algorithm>
#include <functional>
#include <string>

namespace HumanDemo
{
using namespace eacp;
using namespace EACPModels::Render;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
struct ScreenButtons final : UI::Component
{
    ScreenButtons() { addChildren({camera, pause, restart}); }

    static float height() { return Graphics::primaryPointerIsTouch() ? 44.f : 28.f; }

    void resized() override
    {
        auto area = getLocalBounds();
        auto scale = (area.w - gap * 2.f) / (wantedWidth - gap * 2.f);
        auto left = 0.f;

        auto place = [&](UI::Button& button, float width)
        {
            button.setBounds({left, 0.f, width * scale, area.h});
            left += width * scale + gap;
        };

        place(camera, cameraWidth);
        place(pause, pauseWidth);
        place(restart, restartWidth);
    }

    static constexpr auto gap = 8.f;
    static constexpr auto cameraWidth = 176.f;
    static constexpr auto pauseWidth = 66.f;
    static constexpr auto restartWidth = 88.f;
    static constexpr auto wantedWidth =
        cameraWidth + pauseWidth + restartWidth + gap * 2.f;

    UI::Button camera;
    UI::Button pause;
    UI::Button restart {"Start over"};
};

// C, Space and R as buttons in the bottom right corner, clear of the person's face
// and of the open settings panel. A press hands the keyboard back to the view.
struct ScreenControls final
    : UI::HostFor<ScreenButtons>
    , EACPModels::Controls::CoverableOverlay
{
    explicit ScreenControls(Graphics::View& viewToCover)
        : HostFor(UI::HostOptions {.background = Graphics::Color::transparent()})
        , CoverableOverlay(static_cast<Graphics::View&>(*this))
        , view(viewToCover)
    {
        auto seeThrough = UI::Theme {};
        seeThrough.set(UI::ThemeKeys::panel, {0.16f, 0.17f, 0.21f, 0.5f});
        seeThrough.set(UI::ThemeKeys::outline, {1.f, 1.f, 1.f, 0.2f});
        setTheme(seeThrough);
        setTransparent(true);
        setRespectsSafeArea(false);
        setAcceptsFileDrops(false);
        root.camera.onClick = [this] { onCamera(); };
        root.pause.onClick = [this] { onPause(); };
        root.restart.onClick = [this] { onRestart(); };
        view.addSubview(*this);
    }

    void show(const std::string& cameraName, bool playing)
    {
        root.camera.setText("Camera: " + cameraName);
        root.pause.setText(playing ? "Pause" : "Play");
    }

    // For the view to call every frame, as its size and safe area change.
    void layout()
    {
        auto area = view.getLocalBounds();
        auto insets = view.getSafeAreaInsets();
        auto room = area.w - insets.left - insets.right - margin * 2.f;
        auto width = std::clamp(room, 0.f, ScreenButtons::wantedWidth);
        auto height = ScreenButtons::height();
        auto place = Graphics::Rect {area.w - insets.right - margin - width,
                                     area.h - insets.bottom - margin - height,
                                     width,
                                     height};

        if (place == getBounds())
            return;

        setBounds(place);
        HostFor::resized();
    }

    float coveredHeight() const { return view.getLocalBounds().h - getBounds().y; }

    void mouseUp(const Graphics::MouseEvent& event) override
    {
        HostFor::mouseUp(event);
        setFocusedComponent(nullptr);
        view.focus();
    }

    static constexpr auto margin = 12.f;

    std::function<void()> onCamera = [] {};
    std::function<void()> onPause = [] {};
    std::function<void()> onRestart = [] {};

private:
    Graphics::View& view;
};

// How far down the view the open panel reaches, and nothing while it is closed.
inline float openPanelBottom(EACPModels::Controls::SettingsOverlay& settings)
{
    return settings.isOpen() ? settings.getHost().getBounds().bottom() : 0.f;
}

inline bool isChoosingResolution(EACPModels::Controls::SettingsOverlay& settings)
{
    return settings.getHost().root.isChoosing();
}
#else
// Where eacp has no text to draw buttons with.
struct ScreenControls
{
    explicit ScreenControls(Graphics::View&) {}

    void show(const std::string&, bool) {}
    void layout() {}
    void setShown(bool) {}
    float coveredHeight() const { return 0.f; }

    std::function<void()> onCamera = [] {};
    std::function<void()> onPause = [] {};
    std::function<void()> onRestart = [] {};
};

inline float openPanelBottom(EACPModels::Controls::SettingsOverlay&)
{
    return 0.f;
}

inline bool isChoosingResolution(EACPModels::Controls::SettingsOverlay&)
{
    return false;
}
#endif
} // namespace HumanDemo
