#pragma once

#include "FightScene.h"

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace OverclockDemo
{
// A 90 second loop in a street after rain, which gives way to a world of
// circuitry. Space pauses, 1 to 9 jump to a shot and the left and right arrows
// to the one before and after. A drag takes a free camera; C or a double click
// goes back. S turns shadows on and off, G bloom, D depth of field, M motion
// blur, H the haze and U cycles the render resolution.
struct OverclockView final : TouchNavigable<GPU::GPUView>
{
    explicit OverclockView(
        OverclockQuality qualityToUse = overclockQualityForThisDevice(),
        const BenchSettings& benchSettings = {},
        double startSeconds = 0.0,
        bool settingsOpen = false,
        const RehearsalPlan& plan = {});

    void jumpTo(double secondsToShow);

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    OverclockQuality quality;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};
    Controls::FrameReadout readout {*this, resolution, settings};

private:
    void addLoading(double startSeconds, const RehearsalPlan& plan);
    void addPerforming();
    const CapturedPair* getCapturedPair() const;
    void applySettings(const BenchSettings& benchSettings);
    void updateScene(Threads::FrameTime time);
    void renderScene(GPU::Frame& frame);
    CameraShot currentShot() const;
    void followShot();
    void showShot(int wanted);
    void setFreeCamera(bool free);
    bool changeSetting(std::uint16_t keyCode);
    void cut();
    void updateTitle();

    std::optional<FightScene> scene;
    Blocks::CircuitWorld circuit {circuitLook()};
    OrbitCamera orbit;
    OrbitLimits navigation;
    FrameBench bench;

    double seconds = 0.0;
    float frameSeconds = 1.f / 60.f;
    CameraShot shot;
    bool playing = true;
    bool flying = false;
    // At its first moment, behind a loading screen that waits for pipelines.
    bool heldAtStart = false;
    bool wantsDepthOfField = true;
    bool wantsFullScreen = false;
    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Overclock"};
};
} // namespace OverclockDemo
