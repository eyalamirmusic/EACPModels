#pragma once

#include "RippleKernels.h"
#include "RippleMaths.h"

#include <optional>

// Ripples on a rectangle of level water: the damped wave equation over a
// heightfield, in compute, with walls that reflect. Drops and strokes are
// queued as they happen; advance records the steps a frame is due, and
// getField is what a surface, or anything else, reads the water from through
// a RippleReceiver (RippleSampling.h).
//
// It runs in fixed steps, so the frame rate changes neither the speed nor the
// shape of the ripples, and takes as many steps a second as its grid needs to
// stay stable (rippleStepSeconds). A drop's radius should span a few cells:
// see minRippleRadiusCells.
namespace EACPModels::Blocks
{
class RippleSimulation final
{
public:
    RippleSimulation();
    explicit RippleSimulation(const RippleSettings& settingsToUse);
    ~RippleSimulation();
    RippleSimulation(RippleSimulation&&) noexcept;
    RippleSimulation& operator=(RippleSimulation&&) noexcept;

    // Another grid or rectangle starts again from still water; the rest
    // applies to the water as it is.
    void setSettings(const RippleSettings& settingsToUse);
    const RippleSettings& getSettings() const { return settings; }

    // Queued until the next step, in world units: see makeRippleDrop and
    // makeRippleStroke. False when it describes nothing or the queue already
    // holds maxRippleDisturbances.
    bool addDrop(const Vec2& centre, float radius, float strength);
    bool addStroke(const Vec2& start, const Vec2& end, float radius, float strength);
    int getQueuedDisturbances() const { return queued.size(); }

    // Still water, with nothing queued.
    void reset();

    // Records the steps due after elapsedSeconds more into the pass, once a
    // frame. Nothing without a device or when the kernels did not build.
    // Returns how many steps it recorded.
    int advance(GPU::ComputePass& pass, float elapsedSeconds);

    // The latest field, valid to draw once the pass given to advance has
    // ended. Its buffer changes from frame to frame, and is null before the
    // first advance.
    RippleField getField() const;

    // The bytes of the grid's buffers, 0 before the first advance.
    std::int64_t allocatedBytes() const;

private:
    bool prepare();
    bool prepareKernels();
    bool hasBuffers() const;
    void fillWithStillWater();
    void applyDisturbances(GPU::ComputePass& pass);
    void step(GPU::ComputePass& pass, double stepSeconds);

    RippleSettings settings;
    RippleClock clock;
    Vector<RippleDisturbance> queued;
    OwningPointer<RipplePotentialKernel> potentialKernel;
    OwningPointer<RippleDisturbKernel> disturbKernel;
    OwningPointer<RippleStepKernel> stepKernel;
    OwningPointer<GPU::StreamingBuffers> disturbanceStream;
    // Two once made, the latest state in states[latest].
    Vector<GPU::Buffer> states;
    std::optional<GPU::Buffer> potential;
    int latest = 0;
};
} // namespace EACPModels::Blocks
