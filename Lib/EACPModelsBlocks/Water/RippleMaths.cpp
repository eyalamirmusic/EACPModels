#include "RippleMaths.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto minRippleCells = 8;
constexpr auto maxRippleCells = 2048;
constexpr auto rippleGroupCells = 8;
constexpr auto minRippleExtent = 1e-3f;

// Frame lengths arrive rounded, so a step due within this share of itself is
// taken now rather than a frame late.
constexpr auto rippleStepSlack = 1e-3;

int cellsAlongLongerSide(RippleQuality quality)
{
    switch (quality)
    {
        case RippleQuality::Low:
            return 128;
        case RippleQuality::Medium:
            return 256;
        case RippleQuality::High:
            return 384;
    }

    return 256;
}

int wholeGroups(float cells)
{
    auto groups = static_cast<int>(std::ceil(cells / rippleGroupCells - 1e-3f));
    return std::max(groups, 1) * rippleGroupCells;
}

float finiteOr(float value, float fallback)
{
    return std::isfinite(value) ? value : fallback;
}

bool describesRipple(const Vec2& point, float radius, float strength)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(radius)
           && std::isfinite(strength) && radius > 0.f && strength != 0.f;
}

float carriedRadius(const RippleSettings& settings, float radius)
{
    auto cell = rippleCellSize(settings);
    return std::max(radius, std::max(cell.x, cell.y) * minRippleRadiusCells);
}

// The kernels add the Laplacian of a potential to the heights. A drop's is
// (1 - s^2)^3, whose Laplacian at the centre is -12 / radius^2.
constexpr auto dropCurvature = 12.f;

// A stroke's is the same swept along the path, 32 / 35 of a radius across the
// middle, whose Laplacian there is -7 / radius^2 once divided by that.
constexpr auto strokeCurvature = 7.f;
constexpr auto strokeSweep = 32.f / 35.f;
} // namespace

RippleSettings
    makeRippleSettings(const Vec2& origin, const Vec2& size, RippleQuality quality)
{
    auto settings = RippleSettings {};
    settings.origin = origin;
    settings.size = size;
    settings = sanitizeRippleSettings(settings);

    auto cellsPerUnit = static_cast<float>(cellsAlongLongerSide(quality))
                        / std::max(settings.size.x, settings.size.y);
    settings.columns = wholeGroups(settings.size.x * cellsPerUnit);
    settings.rows = wholeGroups(settings.size.y * cellsPerUnit);

    if (quality == RippleQuality::Low)
        settings.stepsPerSecond *= 0.5f;

    return settings;
}

RippleSettings sanitizeRippleSettings(const RippleSettings& settings)
{
    auto defaults = RippleSettings {};
    auto result = settings;
    result.origin.x = finiteOr(settings.origin.x, defaults.origin.x);
    result.origin.y = finiteOr(settings.origin.y, defaults.origin.y);
    result.size.x =
        std::max(finiteOr(settings.size.x, defaults.size.x), minRippleExtent);
    result.size.y =
        std::max(finiteOr(settings.size.y, defaults.size.y), minRippleExtent);
    result.columns = std::clamp(settings.columns, minRippleCells, maxRippleCells);
    result.rows = std::clamp(settings.rows, minRippleCells, maxRippleCells);
    result.waveSpeed =
        std::max(finiteOr(settings.waveSpeed, defaults.waveSpeed), 0.f);
    result.damping = std::max(finiteOr(settings.damping, defaults.damping), 0.f);
    result.stepsPerSecond = std::clamp(
        finiteOr(settings.stepsPerSecond, defaults.stepsPerSecond), 1.f, 1000.f);
    result.maxStepsPerFrame = std::max(settings.maxStepsPerFrame, 1);
    return result;
}

Vec2 rippleCellSize(const RippleSettings& settings)
{
    return {settings.size.x / static_cast<float>(settings.columns),
            settings.size.y / static_cast<float>(settings.rows)};
}

double rippleStabilityLimit(const RippleSettings& settings)
{
    auto cell = rippleCellSize(settings);
    auto cellsPerSecond =
        settings.waveSpeed * std::hypot(1.0 / cell.x, 1.0 / cell.y);

    if (cellsPerSecond <= 0.0)
        return std::numeric_limits<double>::infinity();

    return 1.0 / cellsPerSecond;
}

double rippleStepSeconds(const RippleSettings& settings)
{
    return std::min(1.0 / settings.stepsPerSecond,
                    rippleStabilityLimit(settings) * rippleStabilityMargin);
}

int RippleClock::takeSteps(double elapsedSeconds, double stepSeconds, int maxSteps)
{
    if (!(elapsedSeconds > 0.0) || !(stepSeconds > 0.0))
        return 0;

    pendingSeconds += elapsedSeconds;
    auto due = std::floor(pendingSeconds / stepSeconds + rippleStepSlack);

    if (due > maxSteps)
    {
        pendingSeconds = 0.0;
        return maxSteps;
    }

    pendingSeconds -= due * stepSeconds;
    return static_cast<int>(due);
}

double RippleClock::lagSeconds(double stepSeconds) const
{
    return std::clamp(stepSeconds - pendingSeconds, 0.0, stepSeconds);
}

std::optional<RippleDisturbance> makeRippleDrop(const RippleSettings& settings,
                                                const Vec2& centre,
                                                float radius,
                                                float strength)
{
    if (!describesRipple(centre, radius, strength))
        return {};

    auto carried = carriedRadius(settings, radius);
    auto shallower = (radius / carried) * (radius / carried);
    auto amplitude = strength * shallower * carried * carried / dropCurvature;
    return RippleDisturbance {{centre.x, centre.y, 1.f, 0.f},
                              {carried, amplitude, 0.f, 0.f}};
}

std::optional<RippleDisturbance> makeRippleStroke(const RippleSettings& settings,
                                                  const Vec2& start,
                                                  const Vec2& end,
                                                  float radius,
                                                  float strength)
{
    auto travel = Vec2 {end.x - start.x, end.y - start.y};
    auto distance = std::hypot(travel.x, travel.y);

    if (!describesRipple(start, radius, strength) || !std::isfinite(distance)
        || distance <= 0.f)
        return {};

    auto carried = carriedRadius(settings, radius);
    auto shallower = radius / carried;
    auto amplitude =
        strength * shallower * carried * carried / (strokeCurvature * strokeSweep);
    return RippleDisturbance {
        {start.x, start.y, travel.x / distance, travel.y / distance},
        {carried, amplitude, distance, 0.f}};
}

RippleField makeRippleField(const RippleSettings& settings,
                            const GPU::Buffer* buffer,
                            double lagSeconds)
{
    auto cell = rippleCellSize(settings);
    return {buffer,
            {settings.origin.x, settings.origin.y, 1.f / cell.x, 1.f / cell.y},
            {static_cast<float>(settings.columns),
             static_cast<float>(settings.rows),
             static_cast<float>(lagSeconds),
             buffer != nullptr ? 1.f : 0.f}};
}

std::int64_t rippleSimulationBytes(const RippleSettings& settings)
{
    constexpr auto floatsPerCell = 5;
    return static_cast<std::int64_t>(settings.columns) * settings.rows
           * floatsPerCell * static_cast<std::int64_t>(sizeof(float));
}
} // namespace EACPModels::Blocks
