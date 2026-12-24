#pragma once

#include "Bench/FrameBench.h"
#include "DeviceQuality.h"

#include <EACPModelsBlocks/Quality/QualityGovernor.h>
#include <EACPModelsBlocks/Quality/ResolutionSetting.h>

#include <functional>
#include <optional>
#include <string>

namespace EACPModels::Render
{
// The app's ray tracing, for AdaptiveQuality to turn off, and back on where
// that did not help.
struct RayTracingSwitch
{
    std::function<bool()> isOn = [] { return false; };
    std::function<void()> turnOff = [] {};
    std::function<void()> turnOn = [] {};

    // Whether the frames are still drawn as before the last switch, as while
    // Renderer builds the pipelines for it.
    std::function<bool()> isWaiting = [] { return false; };
};

struct Renderer;
struct RenderOptions;

// For a view that draws these options with this renderer, both of which
// outlive the switch.
RayTracingSwitch makeRayTracingSwitch(const Renderer& renderer,
                                      const RenderOptions& options,
                                      std::function<void(bool)> setRayTracing);

// Whether an app's quality follows its frame rate from the start: at Reduced
// quality, unless the settings ask for it or for none, hold the render scale
// or the ray tracing to what they say, or time the frames.
bool startsAdaptive(DeviceQuality quality, const BenchSettings& settings);

// Lowers what a view draws while its frames come late, and raises it again
// once there is room, through the blocks' QualityGovernor. The steps are the
// shares of Auto's render scale that renderResolutionChoices() lists, then no
// ray tracing where the app has it on, which stays off unless the governor
// finds that its drops did not help. A resolution other than Auto, or ray
// tracing the app says someone switched, is a choice and is left as it is.
// Controls::FrameReadout times the frames for it.
class AdaptiveQuality
{
public:
    explicit AdaptiveQuality(Blocks::ResolutionSetting& resolutionToSet);

    void start(DeviceQuality quality,
               const BenchSettings& settings,
               RayTracingSwitch rayTracingToUse = {});

    // Off gives Auto its whole scale back, and the ray tracing where its drop
    // was not yet known to help.
    void setEnabled(bool shouldBeEnabled);
    bool isEnabled() const { return enabled; }

    // Someone switched the ray tracing by a key or a panel, on or off.
    void keepChosenRayTracing();

    // With no frame open. Returns whether it changed what is drawn.
    bool addFrame(const Blocks::QualityGovernor::FrameTimes& frame);

    bool hasDroppedRayTracing() const { return droppedRayTracing; }
    const Blocks::QualityGovernor& getGovernor() const { return governor; }

    // "75%, GPU limited (GPU)": the share of Auto's scale, how frames keep up
    // and whether the GPU's times or the display's tell.
    std::string describe() const;

private:
    struct Choices
    {
        bool operator==(const Choices&) const = default;

        bool scales = false;
        bool dropsRayTracing = false;
        std::optional<float> fixedScale;
        Blocks::UpscaleSize output;
        float wholeScale = 0.f;
    };

    void stopSwitchingRayTracing();
    void switchRayTracing(bool on);
    bool abandonDrops();
    bool wasDrawnWaiting();
    Choices findChoices() const;
    bool haveChoicesChanged() const;
    bool followChoices();
    void restartGovernor();
    Vector<float> listShares() const;
    void applyLevel();
    void report() const;

    Blocks::ResolutionSetting& resolution;
    RayTracingSwitch rayTracing;
    bool enabled = false;
    bool mayDropRayTracing = false;
    bool droppedRayTracing = false;
    // Dropped, but not yet known to help.
    bool triesWithoutRayTracing = false;
    bool wasWaiting = false;
    bool hasStarted = false;

    Choices choices;
    // The lowest first.
    Vector<float> shares;
    Blocks::QualityGovernor governor;
};
} // namespace EACPModels::Render
