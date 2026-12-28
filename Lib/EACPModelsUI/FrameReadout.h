#pragma once

#include "CoverableOverlay.h"
#include "Overlay.h"

#include <EACPModelsRender/AdaptiveQuality.h>
#include <EACPModelsRender/Bench/FrameBench.h>
#include <EACPModelsRender/Bench/FrameMonitor.h>

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
#include <eacp/UI/UI.h>
#endif

#include <string>

namespace EACPModels::Controls
{
#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
class FrameReadoutPanel final : public eacp::UI::Component
{
public:
    void setLines(Vector<std::string> newLines);
    const Vector<std::string>& getLines() const;

    Graphics::Point getWantedSize() const;

    void paint(eacp::UI::Graphics& g) override;

private:
    Vector<std::string> lines;
};

// Presses go through it to the view behind.
class FrameReadoutHost final
    : public eacp::UI::HostFor<FrameReadoutPanel>
    , public CoverableOverlay
{
public:
    FrameReadoutHost();

    Graphics::View* hitTest(const Graphics::Point& point) override;
};
#endif

// What the latest frames took, with the sizes drawn and shown, in the top
// right corner of a view that draws continuously. Hidden until show(), its
// "Frame times" checkbox in the settings, or --frame-times, and timing nothing
// until then unless adaptQuality() has the quality follow the frame rate.
// Declared after the settings:
//
//     RenderResolution resolution;
//     Controls::SettingsOverlay settings {*this, resolution};
//     Controls::FrameReadout readout {*this, resolution, settings};
//
//     void update(...) { auto timing = readout.timeUpdate(); ... }
//     void render(...) { auto timing = readout.timeRender(); ... }
//
// While shown it also prints its lines each time every frame it averages is a
// new one, to copy from a terminal or a web page's output. Where eacp has no
// text to draw with, that is all it does.
class FrameReadout
{
public:
    enum class Stage
    {
        Update,
        Render
    };

    class [[nodiscard]] Timing
    {
    public:
        Timing(FrameReadout& readoutToUse, Stage stageToTime);
        ~Timing();

        Timing(const Timing&) = delete;
        Timing& operator=(const Timing&) = delete;

    private:
        FrameReadout& readout;
        Stage stage;
        bool active;
    };

    FrameReadout(Graphics::View& viewToCover,
                 Blocks::ResolutionSetting& resolutionToShow,
                 SettingsOverlay& settings);

    // Shows it when they ask for it, but not over a bench run.
    void applyBenchSettings(const Render::BenchSettings& settings);

    // Has the frames it times choose the quality, on from the start where
    // Render::startsAdaptive says so, with an "Adaptive quality" checkbox in
    // the settings. Called once, after the settings are applied. Only in a
    // window: a picture drawn off-screen stays the same whatever it takes.
    void adaptQuality(Render::DeviceQuality quality,
                      const Render::BenchSettings& settings,
                      Render::RayTracingSwitch rayTracing = {});
    const Render::AdaptiveQuality& getAdaptiveQuality() const { return adaptive; }

    // For the view to call when someone switches its ray tracing.
    void keepChosenRayTracing() { adaptive.keepChosenRayTracing(); }

    void show(bool shouldBeShown);
    bool isShown() const;
    void toggle() { show(!isShown()); }

    Timing timeUpdate();
    Timing timeRender();

    const Render::FrameMonitor& getMonitor() const;
    Vector<std::string> describe() const;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    FrameReadoutHost& getHost() { return host; }
#endif

private:
    bool isTiming() const;
    void adaptToLatestFrame();
    void begin(Stage stage);
    void end(Stage stage);
    void restartOnNewSize();
    void refreshWhenDue();
    void refreshPanel();
    void printWhenAllNew();

    Graphics::View& view;
    const Blocks::ResolutionSetting& resolution;
    SettingsOverlay& overlay;
    Render::FrameMonitor monitor;
    Render::AdaptiveQuality adaptive;
    bool canAdapt = false;
    Blocks::UpscaleSize timedInput;
    Blocks::UpscaleSize timedOutput;
    eacp::Time::Stopwatch sinceRefresh;
    int framesSincePrint = 0;
    bool shown = false;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    FrameReadoutHost host;
#endif
};
} // namespace EACPModels::Controls
