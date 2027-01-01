#pragma once

#include "FreeCamera.h"
#include "LivingPerson.h"
#include "ScreenControls.h"
#include "Studio.h"

#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace HumanDemo
{
using namespace eacp;
using namespace EACPModels::Render;

struct HumanStart
{
    // Seconds into the loop.
    float at = 0.f;
    // Without it the sequence cuts between the cameras.
    std::optional<Shot> heldShot;
    LifeLayers layers;
    // Without it, as the device's quality has it (RenderOptions::skinDiffusion).
    std::optional<bool> skinDiffusion;
    BenchSettings bench;
};

// A person stands, looks about and walks in a studio. C goes from the sequence's
// own cuts to each camera in turn, Space pauses, R starts over, and 1, 2, 3 and 4
// turn breathing, gaze, hands and hair on and off. Without a keyboard, buttons at
// the bottom do the first three and the settings panel the rest. A drag orbits the
// person and the wheel or a pinch zooms, until C, the camera button or a double
// click goes back to the shots.
struct HumanView final : TouchNavigable<GPU::GPUView>
{
    explicit HumanView(const HumanStart& startToUse = {});

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;
    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    // From the start of the loop, a sixtieth of a second at a time.
    void goTo(float seconds);

    HumanStart start;
    LifeLayers layers;
    AnimatedModel stage;
    Model moves;
    OwningPointer<LivingPerson> person;
    DeviceQuality quality = qualityForThisDevice();
    RenderOptions options {studioOptions(quality)};
    Renderer renderer;
    RenderResolution resolution;
    Controls::SettingsOverlay settings {*this, resolution};
    ScreenControls controls {*this};

private:
    // The shot within the picture: how much of its height it takes, and how far
    // below the middle it sits, in picture heights.
    struct PictureFit
    {
        float size = 1.f;
        float drop = 0.f;
    };

    struct Aim
    {
        Vec3 eye;
        Vec3 target;
        // In millimetres, on a sensor 24 mm high.
        float lens = 50.f;
        float fNumber = 4.f;

        float verticalFov() const;
        Aim fitted(const PictureFit& fit) const;
    };

    void addLoading();
    void addLayerToggle(const std::string& name, bool LifeLayers::* layer);
    void addScreenControls();
    void layoutControls();
    void showControls();
    void togglePlaying();
    void startOver();
    float windowShape() const;
    PictureFit pictureFit() const;
    void advance(float deltaSeconds);
    void renderScene(GPU::Frame& frame, Renderer& rendererToUse);
    void buildPipelines(GPU::Frame& frame);
    void cycleCamera();
    OrbitCamera& takeFreeCamera();
    void leaveFreeCamera();
    Vec3 followedTarget() const;
    Vec3 headCentre(float behindEyes) const;
    float focusDistance(const Aim& shown) const;
    Shot currentShot() const;
    Vec3 eyeCentre() const;
    Vec3 shotTarget(Shot shot) const;
    void followPerson(float deltaSeconds);
    void lightPerson();
    Aim aim() const;
    void updateTitle();

    FrameBench bench;
    // Draws behind the loading screen until the device has every pipeline.
    std::optional<Renderer> pipelineRenderer;
    int firstPersonNode = 0;
    Array<int, 2> eyeNodes {-1, -1};
    bool playing = true;
    float panelBottom = 0.f;
    std::optional<FreeCamera> freeCamera;
    std::optional<Shot> followedShot;
    Array<CriticalSpring, 3> followed;
    CriticalSpring followedHeading;
    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Human"};
};
} // namespace HumanDemo
