#pragma once

#include "FrameBench.h"
#include "VaultExhibits.h"
#include "VaultLook.h"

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
// cycles the render scale: automatic (Full quality draws about
// Blocks::defaultRenderPixelBudget pixels and upscales the rest), 1, 0.75
// and 0.5.
struct VaultView final : TouchNavigable<GPU::GPUView>
{
    // Opens file, or the vault the app carries when none is given.
    explicit VaultView(const std::optional<FilePath>& file = {},
                       VaultQuality qualityToUse = qualityForThisDevice(),
                       const BenchSettings& benchSettings = {});

    // False, with loadError() saying why, when the import failed.
    bool loadScene(ImportResult result, const std::string& name);
    bool isLoaded() const;
    const std::string& loadError() const;

    bool hasFlyThrough() const;
    float loopDuration() const;
    float loopTime() const;

    // Poses everything at a time on the loop and pauses.
    void showLoopAt(float seconds);

    // Orbits exhibit `index` of vaultExhibits() close up; false when the
    // scene has no such exhibit.
    bool showExhibit(int index);

    // Back to the file's camera, the loop playing.
    void followFlyThrough();

    // What the view draws with: the file's camera while flying through, the
    // orbit camera otherwise.
    SceneCamera currentCamera() const;

    std::string statusLine() const;

    // Draws at this share of each side, upscaled; none picks it from the
    // output's pixels.
    void setFixedRenderScale(std::optional<float> scale);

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
    RenderOptions options;
    Renderer renderer;

private:
    void useOrbitCamera();
    void cut();
    void updateTitle();
    void setRayTracing(bool on);
    void focusOn(const SceneCamera& shown);
    void applyBenchSettings(const BenchSettings& settings);
    void updateScene(Threads::FrameTime time);
    void renderScene(GPU::Frame& frame);
    void enterFullScreen();
    void chooseRenderScale(Graphics::Point pixelSize);
    void cycleRenderScale();
    std::string describeRenderScale() const;
    BenchFrame drawnFrame(Graphics::Point pixelSize) const;
    void reportDrawnFrame(const BenchFrame& drawn);

    FrameBench bench;
    bool wantsFullScreen = false;
    std::optional<float> fixedRenderScale;
    BenchFrame reportedFrame;
    std::string error;
    std::string shownTitle;
    bool wantsDepthOfField = true;
    bool refocusAtOnce = true;
    float secondsSinceLastFrame = 0.f;
};
} // namespace VaultDemo
