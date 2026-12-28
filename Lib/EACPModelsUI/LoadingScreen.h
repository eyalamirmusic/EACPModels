#pragma once

#include <EACPModels/Loading/LoadSequence.h>
#include <EACPModelsRender/Bench/FrameBench.h>

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
#include "LoadingPanel.h"
#endif

#include <eacp/Core/Threads/AsyncScope.h>
#include <eacp/Core/Threads/Timer.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/GPU/GPU.h>

#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace EACPModels::Controls
{
// #0b0d12, also what the view itself shows until its scene is loaded.
inline constexpr auto loadingBackground =
    eacp::Graphics::Color {11.f / 255.f, 13.f / 255.f, 18.f / 255.f, 1.f};

// Loads a view's scene in steps (LoadSequence) once its window is open, under
// a screen with the title, a progress bar and the step's label, which fades
// when the view has drawn a complete frame. The view's last member, with its
// steps added in the constructor:
//
//     Controls::LoadingScreen loading {*this, "Clockwork Workshop"};
//
//     loading.addWork("Reading the workshop", importWorkshop,
//                     [this](ImportResult result) { ... });
//     loading.add("Lighting the workshop", [this] { ... });
//
//     void update(...) { if (!loading.canUpdate()) return; ... }
//     void render(GPU::Frame& frame)
//     { if (!loading.canRender(frame)) return; ... }
//
// A view without a window (a still, an off-screen bench) loads all at once at
// the first of those calls, and shows no screen. One that needs its scene
// sooner calls finishNow(). Keys reach the view meanwhile: it ignores them
// until isLoaded(). The view's overlays (CoverableOverlay) appear once the
// screen is gone.
//
// Where a step throws or calls fail(), the error is logged, the view never
// counts as loaded and the screen stays, saying so: nothing the steps left
// unmade is updated or drawn.
//
// On the web the page draws the screen, told through reportLoading().
class LoadingScreen
{
public:
    LoadingScreen(eacp::GPU::GPUView& viewToCover, std::string title);
    ~LoadingScreen();

    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;

    void add(std::string label, eacp::Callback step, float weight = 1.f);

    template <typename Work, typename Use>
    void addWork(std::string label, Work work, Use use, float weight = 1.f)
    {
        steps.addWork(std::move(label), std::move(work), std::move(use), weight);
    }

    // For a step that leaves nothing for the ones after it to work on.
    void fail(std::string reason);

    // Loads what is left before it returns, and shows no screen. Returns
    // isLoaded(): false where a step failed.
    bool finishNow();

    // That for a run that times its frames, called after the steps are added.
    // In a window, one that failed to load quits with exit code 1.
    void applyBenchSettings(const Render::BenchSettings& settings);

    bool isLoaded() const;
    bool isShown() const;
    const std::string& getError() const;

    bool canUpdate();

    // Clears the frame where it returns false.
    bool canRender(eacp::GPU::Frame& frame);

    // What a scene needs, beyond its pipelines, before it is shown: true once
    // a reflection capture is done, say. Asked between frames.
    std::function<bool()> isSceneComplete = [] { return true; };

    // Called once the scene is loaded, whichever way, unless a step failed.
    std::function<void()> onLoaded = [] {};

private:
    enum class Stage
    {
        Loading,
        FirstFrame,
        Fading,
        Gone,
        Failed
    };

    void startInWindow();
    void loadWithoutWindow();
    void showStep();
    void showFailure();
    void loaded();
    void tick();
    void countCompleteFrame();
    void reveal();
    void remove();

    eacp::GPU::GPUView& view;
    std::string title;
    Stage stage = Stage::Loading;
    bool quitsOnFailure = false;
    int completeFrames = 0;
    eacp::Time::Stopwatch sinceTick;
    float fadeSeconds = 0.f;

#ifdef EACP_MODELS_HAS_SETTINGS_PANEL
    OwningPointer<LoadingHost> host;
#endif

    std::optional<eacp::Threads::Timer> ticks;
    LoadSequence steps;
    eacp::Threads::AsyncScope async;
};
} // namespace EACPModels::Controls
