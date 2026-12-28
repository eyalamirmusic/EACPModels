#pragma once

#include "ConservatoryLook.h"
#include "ConservatoryScene.h"

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace ConservatoryDemo
{
// A Victorian palm house at blue hour, toured by a camera that pulls focus
// from the fountain to the lanterns to the ironwork, or seen from an orbit
// camera kept inside the nave. Space pauses, F switches between the tour and
// the orbit camera (a drag also switches to orbiting, a double click or
// double tap back to the tour), V holds the file's own view, 1 to 9 jump to a
// stop of the tour. T turns the ray-traced lighting on and off, I its global
// illumination alone, P the particles, S shadows, G bloom, A temporal
// antialiasing, E auto-exposure, C colour grading, H the haze and light
// shafts, D depth of field, L the lens's vignette, aberration, streaks and grain,
// W the pool's ripples and caustics, = and - change the exposure
// compensation, U cycles the render resolution: automatic (within
// conservatoryPixelBudget), 100%, 75%, 67% and 50%, Y shows the frame times. The
// Settings button sets that and ray tracing on screen. Ray tracing starts off
// at Reduced quality.
struct ConservatoryView final : TouchNavigable<GPU::GPUView>
{
    // Opens file, or the palm house the app carries when none is given, once
    // loading runs its steps.
    explicit ConservatoryView(const std::optional<FilePath>& file = {},
                              DeviceQuality qualityToUse = qualityForThisDevice(),
                              const BenchSettings& benchSettings = {},
                              float tourSeconds = 0.f,
                              bool holdTour = false,
                              bool settingsOpen = false);

    // Tours from here on, the clip where the tour has it. Only the palm house
    // is toured: another file keeps its own camera. Needs the scene loaded, as
    // tour does.
    void startTourAt(float seconds);

    // The file's camera, or the framed scene without one.
    void holdFileView();

    SceneCamera currentCamera();
    std::string statusLine() const;

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    DeviceQuality quality;
    AnimatedModel house;
    std::string sceneName;
    Tour tour;
    FlyThroughCamera camera;
    OrbitLimits navigation;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution {quality};
    Controls::SettingsOverlay settings {*this, resolution};
    Controls::FrameReadout readout {*this, resolution, settings};

private:
    void addLoading(const std::optional<FilePath>& file,
                    float tourSeconds,
                    bool holdTour);
    void showModel(ImportResult result, const std::string& name);
    void furnishScene();
    void useOrbitCamera();
    void toggleTour();
    void cut();
    float sceneSeconds() const { return static_cast<float>(seconds); }
    void updateTitle();
    void updateScene(Threads::FrameTime time);
    void renderScene(GPU::Frame& frame, Renderer& rendererToUse);
    void buildPipelines(GPU::Frame& frame);
    void focusOn(const SceneCamera& shown);
    void applySettings(const BenchSettings& benchSettings);
    void setRayTracing(bool on);
    void chooseRayTracing(bool on);
    void toggleGlobalIllumination();
    void toggleParticles();
    void toggleHaze();
    void enterFullScreen();
    bool changeSetting(std::uint16_t keyCode);
    void reportSettings() const;

    FrameBench bench;
    CameraStop shownStop;
    Vector<Blocks::ParticleField> particles;
    double seconds = 0.0;

    // Where the tour's camera stays while the scene moves on, to time one view.
    std::optional<float> heldTourSeconds;
    bool modelLoaded = false;
    bool touring = false;
    bool playing = true;
    bool wantsDepthOfField = true;
    bool wantsGlobalIllumination = true;
    bool wantsFullScreen = false;
    std::string shownTitle;

    // Only on the web, until the browser has built in the background the
    // pipelines the scene opens with. Draws are left out meanwhile, so this
    // renderer takes them: the environment is baked only once.
    std::optional<Renderer> pipelineRenderer;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "The Conservatory"};
};
} // namespace ConservatoryDemo
