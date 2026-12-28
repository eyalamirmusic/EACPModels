#pragma once

#include "VaultExhibits.h"
#include "VaultLook.h"

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace VaultDemo
{
// A collector's vault at night, seen through the file's camera as its "Loop"
// clip plays, or from an orbit camera. Space pauses, F switches between the
// fly-through and the orbit camera (a drag also switches to orbiting, a
// double click or double tap back to the fly-through), 1 to 6 orbit an
// exhibit close up, R reframes the whole vault, S turns shadows on and off,
// G bloom, A temporal antialiasing, E auto-exposure, C colour grading,
// T the ray-traced reflections, shadows and occlusion, H the light shafts'
// haze, D depth of field (the fly-through's only, focused on the exhibit in
// the middle of the picture), = and - change the exposure compensation, U
// cycles the render scale: automatic (each quality draws about its
// renderPixelBudgetFor pixels and upscales the rest), 100%, 75%, 67% and
// 50%, Y shows the frame times. The Settings button sets that, ray tracing and
// the light shafts on screen. Ray tracing starts off where
// rayTracingIsAffordable says no; while it is off a reflection probe, captured
// when first needed, gives the surfaces the room to reflect.
struct VaultView final : TouchNavigable<GPU::GPUView>
{
    // Opens file, or the vault the app carries when none is given, once loading
    // runs its steps.
    explicit VaultView(const std::optional<FilePath>& file = {},
                       VaultQuality qualityToUse = qualityForThisDevice(),
                       const BenchSettings& benchSettings = {});

    // False, with loadError() saying why, when the import failed.
    bool isLoaded() const;
    const std::string& loadError() const;

    bool hasFlyThrough() const;
    float loopDuration() const;
    float loopTime() const;

    // Orbits exhibit `index` of vaultExhibits() close up; false when the
    // scene has no such exhibit.
    bool showExhibit(int index);

    // Back to the file's camera, the loop playing.
    void followFlyThrough();

    // What the view draws with: the file's camera while flying through, the
    // orbit camera otherwise.
    SceneCamera currentCamera() const;

    std::string statusLine() const;

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    VaultQuality quality;
    AnimatedModel vault;
    std::string sceneName;
    FlyThroughCamera camera;
    OrbitLimits navigation;
    RenderOptions options;
    Renderer renderer;
    RenderResolution resolution {quality};
    Controls::SettingsOverlay settings {*this, resolution};
    Controls::FrameReadout readout {*this, resolution, settings};

private:
    void addLoading(const std::optional<FilePath>& file);
    void showModel(ImportResult result, const std::string& name);
    void startScene();
    void useOrbitCamera();
    void cut();
    void updateTitle();
    void setRayTracing(bool on);
    void chooseRayTracing(bool on);
    void focusOn(const SceneCamera& shown);
    void applyBenchSettings(const BenchSettings& benchToApply);
    void updateScene(Threads::FrameTime time);
    void renderScene(GPU::Frame& frame);
    void enterFullScreen();
    void reportDrawnFrame(const BenchFrame& drawn);

    FrameBench bench;
    bool wantsFullScreen = false;
    BenchFrame reportedFrame;
    std::string error;
    std::string shownTitle;
    bool wantsDepthOfField = true;
    bool wantsReflectionProbe = false;
    bool refocusAtOnce = true;
    float secondsSinceLastFrame = 0.f;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "The Vault"};
};
} // namespace VaultDemo
