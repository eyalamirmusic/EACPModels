#pragma once

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace RallyCockpitDemo
{
using namespace eacp;
using namespace EACPModels;
using namespace EACPModels::Render;

// The cockpit the app carries inside itself: Assets/RallyCockpit.glb, which
// blender_export_assets generates from Assets/src/RallyCockpit.py and embeds.
ImportResult importCockpit();

// A rally car's cockpit on a wet forest road under an overcast, misty sky,
// seen through the file's onboard camera while the wiper sweeps on the
// file's clip and rain runs down the windshield. Onboard, a drag turns the
// driver's head, which springs back when let go. Space pauses, F switches
// between the onboard and an orbit camera (a right drag or the wheel also
// switches to orbiting), R reframes the orbit camera, S turns shadows on
// and off, M the mist, B motion blur, W the rain, A temporal antialiasing,
// T ray-traced reflections, shadows and occlusion, = and - change exposure,
// U cycles the render resolution, Y shows the frame times. Ray tracing starts
// off at Reduced quality.
struct CockpitView final : TouchNavigable<GPU::GPUView>
{
    // Opens file, or the cockpit the app carries when none is given, once
    // loading runs its steps. Of the bench settings it takes the ray tracing,
    // render scale and frame times.
    explicit CockpitView(const std::optional<FilePath>& file = {},
                         const BenchSettings& benchSettings = {});

    SceneCamera currentCamera() const;
    std::string statusLine() const;

    // Ray traced, the scene is single-sampled and resolved by temporal
    // antialiasing; without, it is multisampled with no temporal history.
    void setRayTracing(bool on);

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseUp(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    AnimatedModel cockpit;
    std::string sceneName;
    FlyThroughCamera camera;
    HeadLookCamera headLook;
    OrbitLimits navigation;
    DeviceQuality quality = qualityForThisDevice();
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution {quality};
    Controls::SettingsOverlay settings {*this, resolution};
    Controls::FrameReadout readout {*this, resolution, settings};

private:
    void addLoading(const std::optional<FilePath>& file);
    void showModel(ImportResult result, const std::string& name);
    void startScene();
    void printScene() const;
    void chooseRayTracing(bool on);
    void cut();
    void reframe();
    void useOrbitCamera();
    void useOnboardCamera();
    void toggleMist();
    void updateTitle();

    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Rally Cockpit"};
};
} // namespace RallyCockpitDemo
