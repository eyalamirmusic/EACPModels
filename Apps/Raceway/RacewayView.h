#pragma once

#include "RaceEffects.h"
#include "RaceLights.h"
#include "RaceMarks.h"

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace RacewayDemo
{
enum class RaceViewpoint
{
    Automatic,
    Chase,
    Onboard,
    Free
};

// A lap of a GT race at golden hour, shown as a broadcast would. Space pauses,
// C cycles the automatic cameras, a chase, an onboard and a free camera (a drag
// takes the free one), a double click or double tap goes back to the automatic
// ones, 1 to 9 and 0 jump to one of the first ten shots, and the left and right
// arrows to the shot before and after. T turns ray tracing on and off, S shadows, G
// bloom, A temporal antialiasing, E auto-exposure, D depth of field, M motion
// blur, H the haze, L the lens, = and - change the exposure compensation and U
// cycles the render resolution. The Settings button has that and ray tracing.
struct RacewayView final : TouchNavigable<GPU::GPUView>
{
    explicit RacewayView(RaceQuality qualityToUse = raceQualityForThisDevice(),
                         const BenchSettings& benchSettings = {},
                         float startSeconds = 0.f,
                         RaceViewpoint viewpointToUse = RaceViewpoint::Automatic,
                         bool settingsOpen = false);

    void jumpTo(double secondsToShow);
    double lapSeconds() const;
    void showFrom(RaceViewpoint wanted);

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    RaceQuality quality;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};

private:
    void addLoading(double startSeconds, RaceViewpoint firstViewpoint);
    void showRace(RaceModel loaded);
    void lightRace(const Blocks::Atmosphere& atmosphere);
    void startRace(double startSeconds, RaceViewpoint firstViewpoint);
    void applySettings(const BenchSettings& benchSettings);
    void updateScene(Threads::FrameTime time);
    void renderScene(GPU::Frame& frame);
    CameraShot currentShot() const;
    void followShot();
    void showShot(int wanted);
    int shotKeyedBy(std::uint16_t keyCode) const;
    void useFreeCamera();
    void cut();
    void setRayTracing(bool on);
    bool changeSetting(std::uint16_t keyCode);
    void reportSettings() const;
    std::string statusLine() const;
    void updateTitle();

    std::optional<RaceScene> scene;
    std::optional<RaceCameras> cameras;
    RaceEffects effects;
    Blocks::SurfaceMarks tyreMarks;
    CarLights carLights;
    KeyLight sun;
    OrbitCamera orbit;
    OrbitLimits navigation;
    FrameBench bench;

    RaceViewpoint viewpoint = RaceViewpoint::Automatic;
    double seconds = 0.0;
    float frameSeconds = 1.f / 60.f;
    // The one of this time and viewpoint, which many places read.
    CameraShot shot;
    bool playing = true;
    // At its first moment, behind a loading screen that waits for pipelines.
    bool heldAtStart = false;
    bool wantsDepthOfField = true;
    bool wantsMotionBlur = true;
    bool wantsFullScreen = false;
    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Raceway"};
};
} // namespace RacewayDemo
