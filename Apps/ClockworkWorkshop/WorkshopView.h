#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace ClockworkWorkshopDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// The workshop the app carries inside itself: Assets/Workshop.glb, which
// blender_export_assets generates from Assets/src/Workshop.py and embeds.
ImportResult importWorkshop();

// A clockwork workshop at night, seen through the file's camera as its one
// clip loops: everything in it moves on that clip, and the candles flicker.
// Space pauses, F switches between the fly-through and an orbit camera (a
// drag also switches to orbiting), R reframes the orbit camera, S turns
// shadows on and off, G bloom, A temporal antialiasing, T ray-traced
// reflections, shadows and occlusion, = and - change exposure, U cycles the
// render resolution.
struct WorkshopView final : TouchNavigable<GPU::GPUView>
{
    // Opens file, or the workshop the app carries when none is given, once
    // loading runs its steps.
    explicit WorkshopView(const std::optional<FilePath>& file = {});

    // False, with loadError() saying why, when the import failed.
    bool isLoaded() const;
    const std::string& loadError() const;

    float loopDuration() const;
    float loopTime() const;

    // What the view draws with: the file's camera while flying through, the
    // orbit camera otherwise.
    SceneCamera currentCamera() const;

    std::string statusLine() const;

    // Ray traced, the scene is single-sampled and resolved by temporal
    // antialiasing; without, it is multisampled with no temporal history.
    void setRayTracing(bool on);

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    AnimatedModel workshop;
    std::string sceneName;
    FlyThroughCamera camera;
    OrbitLimits navigation;
    DeviceQuality quality = qualityForThisDevice();
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution {quality};
    Controls::SettingsOverlay settings {*this, resolution};

private:
    void addSettings();
    void addLoading(const std::optional<FilePath>& file);
    void showModel(ImportResult result, const std::string& name);
    void startScene();
    void printScene() const;
    void updateContinuous();
    // Starts temporal antialiasing's and the traced lighting's history
    // afresh, as after a jump in time or a camera switch.
    void cut();
    void reframe();
    void flickerCandles();
    void useOrbitCamera();
    void updateTitle();

    Vector<PunctualLight> steadyLights;
    std::string error;
    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Clockwork Workshop"};
};
} // namespace ClockworkWorkshopDemo
