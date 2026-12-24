#pragma once

#include <optional>

namespace EACPModels::Render
{
struct RenderOptions;

// What of RenderOptions turning ray tracing on or off changes: the effects
// themselves, and what a game may pair with them, the reflection probe and the
// antialiasing.
struct TracingChoice
{
    static TracingChoice from(const RenderOptions& options);

    void applyTo(RenderOptions& options) const;
    bool isOn() const;

    bool reflections = false;
    bool shadows = false;
    bool occlusion = false;
    bool globalIllumination = false;
    bool reflectionProbe = false;
    bool temporalAntialiasing = false;
    bool sampleShading = false;
    int sampleCount = 1;
};

// When a renderer asked to turn ray tracing on or off changes over: at once,
// or, where its pipelines are built in the background, once they are ready.
// Until then the frames keep the choice shown before.
class TracingSwitch
{
public:
    explicit TracingSwitch(bool waitsToUse);

    void setWaits(bool waitsToUse);

    // Whether a frame asked for these options still draws the choice shown.
    bool isWaiting(const RenderOptions& asked) const;

    // The next frame draws these options as asked, which ends a wait or gives
    // it up. True when it ends one.
    bool show(const RenderOptions& asked);

    const TracingChoice& getShown() const;

    // While waiting: what the tracing itself needs is ready, then everything.
    void setTracingReady();
    bool isTracingReady() const;
    void setReady(bool isReady);

private:
    bool waits = false;
    std::optional<TracingChoice> shown;
    bool tracingReady = false;
    bool ready = false;
};
} // namespace EACPModels::Render
