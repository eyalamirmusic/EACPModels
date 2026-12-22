#include "RippleSimulation.h"

#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto rippleStateCount = 2;
constexpr auto floatsPerRippleState = 2;

GPU::Buffer stillWater(const RippleSettings& settings, int floatsPerCell)
{
    auto zeroes = Vector<float>(settings.columns * settings.rows * floatsPerCell);
    return GPU::Device::shared().makeBuffer(zeroes, GPU::BufferUsage::Storage);
}

bool sharesRippleGrid(const RippleSettings& a, const RippleSettings& b)
{
    return a.columns == b.columns && a.rows == b.rows && a.origin == b.origin
           && a.size == b.size;
}
} // namespace

RippleSimulation::RippleSimulation() = default;
RippleSimulation::~RippleSimulation() = default;
RippleSimulation::RippleSimulation(RippleSimulation&&) noexcept = default;
RippleSimulation& RippleSimulation::operator=(RippleSimulation&&) noexcept = default;

RippleSimulation::RippleSimulation(const RippleSettings& settingsToUse)
    : settings(sanitizeRippleSettings(settingsToUse))
{
}

void RippleSimulation::setSettings(const RippleSettings& settingsToUse)
{
    auto previous = settings;
    settings = sanitizeRippleSettings(settingsToUse);

    if (!sharesRippleGrid(previous, settings))
        reset();
}

bool RippleSimulation::addDrop(const Vec2& centre, float radius, float strength)
{
    auto drop = makeRippleDrop(settings, centre, radius, strength);

    if (!drop.has_value() || queued.size() >= maxRippleDisturbances)
        return false;

    queued.add(*drop);
    return true;
}

bool RippleSimulation::addStroke(const Vec2& start,
                                 const Vec2& end,
                                 float radius,
                                 float strength)
{
    auto stroke = makeRippleStroke(settings, start, end, radius, strength);

    if (!stroke.has_value() || queued.size() >= maxRippleDisturbances)
        return false;

    queued.add(*stroke);
    return true;
}

void RippleSimulation::reset()
{
    queued.clear();
    clock.reset();

    if (!states.empty())
        fillWithStillWater();
}

// New buffers, rather than clearing ones the GPU may still be reading.
void RippleSimulation::fillWithStillWater()
{
    while (states.size() < rippleStateCount)
        states.add(stillWater(settings, floatsPerRippleState));

    for (auto& state: states)
        state = stillWater(settings, floatsPerRippleState);

    potential = stillWater(settings, 1);
    latest = 0;
}

bool RippleSimulation::hasBuffers() const
{
    return states.size() == rippleStateCount && states[0].isValid()
           && states[1].isValid() && potential.has_value() && potential->isValid();
}

bool RippleSimulation::prepareKernels()
{
    if (!stepKernel)
    {
        potentialKernel = makeOwned<RipplePotentialKernel>();
        potentialKernel->prepare();
        disturbKernel = makeOwned<RippleDisturbKernel>();
        disturbKernel->prepare();
        stepKernel = makeOwned<RippleStepKernel>();
        stepKernel->prepare();
        disturbanceStream =
            makeOwned<GPU::StreamingBuffers>(GPU::BufferUsage::Storage);
    }

    return potentialKernel->isValid() && disturbKernel->isValid()
           && stepKernel->isValid();
}

bool RippleSimulation::prepare()
{
    if (!GPU::Device::shared().isValid() || !prepareKernels())
        return false;

    if (states.empty())
        fillWithStillWater();

    return hasBuffers();
}

void RippleSimulation::applyDisturbances(GPU::ComputePass& pass)
{
    if (queued.empty())
        return;

    auto cell = rippleCellSize(settings);
    auto bytes =
        static_cast<std::int64_t>(sizeof(RippleDisturbance)) * queued.size();

    potentialKernel->disturbances = disturbanceStream->write(queued.data(), bytes);
    potentialKernel->potential = *potential;
    potentialKernel->disturbanceCount = static_cast<std::uint32_t>(queued.size());
    potentialKernel->placement =
        Vec4 {settings.origin.x, settings.origin.y, cell.x, cell.y};
    pass.dispatch(*potentialKernel, settings.columns, settings.rows);

    disturbKernel->previous = states[latest];
    disturbKernel->potential = *potential;
    disturbKernel->next = states[1 - latest];
    disturbKernel->curvatureScale =
        Vec2 {1.f / (cell.x * cell.x), 1.f / (cell.y * cell.y)};
    pass.dispatch(*disturbKernel, settings.columns, settings.rows);

    latest = 1 - latest;
    queued.clear();
}

void RippleSimulation::step(GPU::ComputePass& pass, double stepSeconds)
{
    auto cell = rippleCellSize(settings);
    auto seconds = static_cast<float>(stepSeconds);
    auto pull = settings.waveSpeed * settings.waveSpeed * seconds;

    stepKernel->previous = states[latest];
    stepKernel->next = states[1 - latest];
    stepKernel->motion = Vec4 {pull / (cell.x * cell.x),
                               pull / (cell.y * cell.y),
                               std::exp(-settings.damping * seconds),
                               seconds};
    pass.dispatch(*stepKernel, settings.columns, settings.rows);
    latest = 1 - latest;
}

int RippleSimulation::advance(GPU::ComputePass& pass, float elapsedSeconds)
{
    if (!prepare())
        return 0;

    auto stepSeconds = rippleStepSeconds(settings);
    auto steps =
        clock.takeSteps(elapsedSeconds, stepSeconds, settings.maxStepsPerFrame);

    if (steps > 0)
        applyDisturbances(pass);

    for (int i = 0; i < steps; ++i)
        step(pass, stepSeconds);

    return steps;
}

RippleField RippleSimulation::getField() const
{
    return makeRippleField(settings,
                           hasBuffers() ? &states[latest] : nullptr,
                           clock.lagSeconds(rippleStepSeconds(settings)));
}

std::int64_t RippleSimulation::allocatedBytes() const
{
    auto bytes = potential.has_value() ? potential->size() : std::int64_t {0};

    for (const auto& state: states)
        bytes += state.size();

    return bytes;
}
} // namespace EACPModels::Blocks
