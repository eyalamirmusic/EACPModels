#pragma once

#include "../Common.h"

#include <optional>

// The ripple simulation's arithmetic, without a device: the grid, the step
// that keeps the wave equation stable, the clock that turns frames into whole
// steps, and what a disturbance is written to the GPU as.
//
// Water lies level over a rectangle of the world's XZ plane, so every Vec2
// here holds a world x in x and a world z in y.
namespace EACPModels::Blocks
{
struct RippleSettings
{
    bool operator==(const RippleSettings&) const = default;

    // The rectangle's corner of least x and z, and its extent.
    Vec2 origin {-4.f, -6.f};
    Vec2 size {8.f, 12.f};
    int columns = 256;
    int rows = 384;
    // World units per second.
    float waveSpeed = 1.5f;
    // The share of its speed the water loses per second, as an exponent:
    // ripples fade by exp(-damping * t / 2).
    float damping = 0.6f;
    float stepsPerSecond = 120.f;
    // A frame longer than this many steps slows the water down rather than
    // the frame rate.
    int maxStepsPerFrame = 8;
};

// Low is for phones and the web, High for desktops that show the water close.
enum class RippleQuality
{
    Low,
    Medium,
    High
};

// The defaults over a rectangle, with nearly square cells: 128, 256 or 384 of
// them along its longer side. Low also takes half as many steps.
RippleSettings makeRippleSettings(const Vec2& origin,
                                  const Vec2& size,
                                  RippleQuality quality = RippleQuality::Medium);

// The settings with every value brought into the range the simulation runs on.
RippleSettings sanitizeRippleSettings(const RippleSettings& settings);

Vec2 rippleCellSize(const RippleSettings& settings);

// The Courant-Friedrichs-Lewy limit: the longest step the grid stays stable
// at, 1 / (waveSpeed * sqrt(1 / dx^2 + 1 / dz^2)) seconds. Infinite for water
// without waves.
double rippleStabilityLimit(const RippleSettings& settings);

// The share of the limit a step may take.
inline constexpr double rippleStabilityMargin = 0.9;

// The step the simulation takes: 1 / stepsPerSecond, shortened to stay within
// the margin of the limit.
double rippleStepSeconds(const RippleSettings& settings);

// Collects frames' lengths and hands them out as whole steps, so the same
// time takes the same steps however it was cut into frames.
class RippleClock final
{
public:
    // How many steps are due, at most maxSteps: the time beyond is dropped.
    int takeSteps(double elapsedSeconds, double stepSeconds, int maxSteps);

    // How far the last step taken is ahead of the time passed: 0 to a step.
    double lagSeconds(double stepSeconds) const;

    void reset() { pendingSeconds = 0.0; }

private:
    double pendingSeconds = 0.0;
};

// A disturbance as the kernels read it: two float4 records.
struct RippleDisturbance
{
    // The start in xy (world x, z) and the unit direction of travel in zw.
    Vec4 path;
    // Radius, potential amplitude, travelled length (0 for a drop), unused.
    Vec4 shape;
};

inline constexpr int maxRippleDisturbances = 256;

// The narrowest disturbance the grid carries, in cells. One asked for narrower
// is widened to it and made shallower to move the same water.
inline constexpr float minRippleRadiusCells = 2.5f;

// A drop that leaves a hollow `strength` deep at `centre`, its water heaped
// around it within `radius`. Negative strengths raise a mound. Empty where the
// numbers describe nothing.
std::optional<RippleDisturbance> makeRippleDrop(const RippleSettings& settings,
                                                const Vec2& centre,
                                                float radius,
                                                float strength);

// Something dragged from start to end, which leaves a trough `strength` deep
// along its path. The pieces of a drag add up to exactly the whole, so how
// often the pointer reports does not matter; one that did not move leaves
// nothing.
std::optional<RippleDisturbance> makeRippleStroke(const RippleSettings& settings,
                                                  const Vec2& start,
                                                  const Vec2& end,
                                                  float radius,
                                                  float strength);

// The field as the shaders read it (RippleSampling.h).
struct RippleField
{
    // (height, velocity) per cell, cell (x, z) at z * columns + x; null
    // without a simulation.
    const GPU::Buffer* buffer = nullptr;
    // The origin in xy, the cells per world unit in zw.
    Vec4 placement;
    // Columns, rows, the lag in seconds to draw the field at, 1 with a buffer.
    Vec4 grid;
};

RippleField makeRippleField(const RippleSettings& settings,
                            const GPU::Buffer* buffer,
                            double lagSeconds);

// What a simulation of this size allocates on the GPU, its disturbances' few
// kilobytes aside.
std::int64_t rippleSimulationBytes(const RippleSettings& settings);
} // namespace EACPModels::Blocks
