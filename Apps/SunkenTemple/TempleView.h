#pragma once

#include "Flight.h"
#include "LiveSky.h"
#include "Plants.h"
#include "SolidScene.h"
#include "TempleLook.h"
#include "TempleWeather.h"

#include <EACPModelsBlocks/Water/RippleSimulation.h>
#include <EACPModelsUI/EACPModelsUI.h>

#include <eacp/Core/Utils/Random.h>
#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <optional>
#include <string>

namespace SunkenTempleDemo
{
// A flooded jungle temple through a minute-long day, seen along a flight or
// from an orbit camera. A drag over the water ripples it and leaves the
// camera alone; a drag anywhere else orbits, and a double click or double tap
// returns to the flight. 1, 2, 3 and 4 jump to the dawn, the storm, the dusk
// and the night. Space stops the hour and the weather with it, though the
// water still moves, F switches between the flight and the orbit camera, R
// reframes the courtyard, S turns shadows on and off, G bloom, A temporal
// antialiasing, E auto-exposure, C colour grading, T the ray-traced
// reflections, shadows and occlusion, H the mist and its shafts, D depth of
// field (the flight's only), = and - change the exposure, U cycles the render
// scale: automatic, 100%, 75%, 67% and 50%, Y shows the frame times. The
// Settings button sets that, ray tracing and the mist on screen.
struct TempleView final : TouchNavigable<GPU::GPUView>
{
    // Opens the temple once loading runs its steps. Of the bench settings it
    // takes the ray tracing, render scale and frame times.
    explicit TempleView(DeviceQuality qualityToUse = qualityForThisDevice(),
                        const BenchSettings& benchSettings = {});

    bool isLoaded() const { return loaded; }

    // Cuts to a time of the loop.
    void jumpTo(float seconds);
    float getLoopTime() const { return loopTime; }

    // Builds the sky within update, so that every run draws the same frames: at
    // once, or in parts as the web does.
    void drawRepeatably(SkyBuilding building = SkyBuilding::AtOnce);

    void followFlight();

    // The orbit camera, looking up the courtyard.
    void showCourtyard();

    SceneCamera currentCamera() const;

    std::string statusLine() const;

    void update(Threads::FrameTime time) override;
    void render(GPU::Frame& frame) override;

    void mouseDown(const Graphics::MouseEvent& event) override;
    void mouseDragged(const Graphics::MouseEvent& event) override;
    void mouseUp(const Graphics::MouseEvent& event) override;
    void mouseWheel(const Graphics::MouseEvent& event) override;
    void mouseMagnify(const Graphics::MouseEvent& event) override;
    void keyDown(const Graphics::KeyEvent& event) override;

    DeviceQuality quality;
    RenderOptions options;
    RenderResolution resolution {quality};
    Controls::SettingsOverlay settings {*this, resolution};
    Controls::FrameReadout readout {*this, resolution, settings};

    // Seconds the light and the weather run ahead of the flight.
    float hourOffset = 0.f;

private:
    struct WaterTouch
    {
        Vec2 position;
        // Of the hand that stirs there.
        float radius = 0.f;
    };

    void addLoading();
    void showModel(const Model& model);
    void startWeather(const Model& model);
    void startScene();
    bool isSkyDone() const;
    void cut();
    void updateTitle();
    void useOrbitCamera();
    void reframe();
    void followSky(const TempleMoment& moment);
    void breakTheSurface(float seconds);

    // The time of the loop the light and the weather are at.
    float hourOf(float seconds) const;
    void focusOn(const SceneCamera& shown, float seconds);
    void setMist(bool on);
    void chooseRayTracing(bool on);
    void addSettingsToggles();

    Ray rayThrough(const Graphics::Point& point) const;

    // Where the pointer touches the water, when nothing solid is in the way.
    std::optional<WaterTouch> waterUnder(const Graphics::Point& point) const;

    bool loaded = false;
    GpuModel gpuModel;
    GlyphGlow glyphs;
    ReflectedHaze reflectedHaze;
    FloatingPlants floating;
    Renderer renderer;
    SolidScene solids;
    Pool pool;
    OwningPointer<TempleWeather> weather;

    OwningPointer<LiveSky> sky;
    KeyLight keyLight;
    Vec2 cloudOffset;

    Blocks::RippleSimulation ripples;
    // A drag that began on the water stirs it until it ends, even while
    // something solid passes in between.
    bool stirring = false;
    std::optional<WaterTouch> lastTouch;
    float cameraDropsDue = 0.f;
    Random random {7u};
    float pendingWaterSeconds = 0.f;

    OrbitCamera orbit;
    OrbitLimits navigation;
    bool following = true;

    float loopTime = 0.f;
    bool playing = true;
    bool wantsDepthOfField = true;
    bool refocusAtOnce = true;
    float exposureCompensation = 1.f;
    std::string shownTitle;

public:
    // Last, over everything its steps use.
    Controls::LoadingScreen loading {*this, "Sunken Temple"};
};
} // namespace SunkenTempleDemo
