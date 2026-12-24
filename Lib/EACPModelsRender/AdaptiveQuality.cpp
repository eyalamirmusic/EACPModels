#include "AdaptiveQuality.h"
#include "Renderer.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels::Render
{
namespace
{
constexpr auto sameScale = 0.005f;

std::string_view limitName(Blocks::QualityGovernor::Limit limit)
{
    using Limit = Blocks::QualityGovernor::Limit;

    if (limit == Limit::Gpu)
        return "GPU limited";

    if (limit == Limit::Cpu)
        return "CPU limited";

    if (limit == Limit::Display)
        return "display limited";

    return limit == Limit::None ? "on time" : "late";
}
} // namespace

RayTracingSwitch makeRayTracingSwitch(const Renderer& renderer,
                                      const RenderOptions& options,
                                      std::function<void(bool)> setRayTracing)
{
    return {
        .isOn = [&options] { return options.anyRayTracing(); },
        .turnOff = [setRayTracing] { setRayTracing(false); },
        .turnOn = [setRayTracing] { setRayTracing(true); },
        .isWaiting = [&renderer, &options]
        { return renderer.drawsRayTracing(options) != options.anyRayTracing(); }};
}

bool startsAdaptive(DeviceQuality quality, const BenchSettings& settings)
{
    if (settings.isTimed() || settings.noAdaptiveQuality)
        return false;

    if (settings.adaptiveQuality)
        return true;

    auto isHeld = fixedRenderScaleOf(settings).has_value() || settings.rayTracing
                  || settings.noRayTracing;
    return quality == DeviceQuality::Reduced && !isHeld;
}

AdaptiveQuality::AdaptiveQuality(Blocks::ResolutionSetting& resolutionToSet)
    : resolution(resolutionToSet)
{
}

void AdaptiveQuality::start(DeviceQuality quality,
                            const BenchSettings& settings,
                            RayTracingSwitch rayTracingToUse)
{
    rayTracing = std::move(rayTracingToUse);
    mayDropRayTracing = !settings.rayTracing && !settings.noRayTracing;
    droppedRayTracing = false;
    triesWithoutRayTracing = false;
    wasWaiting = false;
    hasStarted = false;
    setEnabled(startsAdaptive(quality, settings));
}

void AdaptiveQuality::setEnabled(bool shouldBeEnabled)
{
    abandonDrops();
    enabled = shouldBeEnabled;
    choices = {};
    shares.clear();

    if (!enabled)
        resolution.setAutoShare(1.f);
}

bool AdaptiveQuality::addFrame(const Blocks::QualityGovernor::FrameTimes& frame)
{
    if (!enabled)
        return false;

    if (wasDrawnWaiting())
    {
        governor.restartTiming();
        return false;
    }

    if (followChoices())
        return true;

    auto hasChanged = governor.addFrame(frame);

    if (hasChanged)
        applyLevel();

    if (triesWithoutRayTracing && !governor.isTryingDrops())
        stopSwitchingRayTracing();

    if (hasChanged)
        report();

    return hasChanged;
}

void AdaptiveQuality::keepChosenRayTracing()
{
    stopSwitchingRayTracing();
    droppedRayTracing = false;
    abandonDrops();
}

bool AdaptiveQuality::abandonDrops()
{
    if (!governor.abandonDrops())
        return false;

    applyLevel();
    return true;
}

void AdaptiveQuality::stopSwitchingRayTracing()
{
    mayDropRayTracing = false;
    triesWithoutRayTracing = false;

    if (std::exchange(choices.dropsRayTracing, false))
        governor.removeLowestLevel();
}

// The frame that ends a wait is still one drawn while waiting.
bool AdaptiveQuality::wasDrawnWaiting()
{
    auto isWaiting = rayTracing.isWaiting();
    return std::exchange(wasWaiting, isWaiting) || isWaiting;
}

AdaptiveQuality::Choices AdaptiveQuality::findChoices() const
{
    return {.scales = resolution.isAuto(),
            .dropsRayTracing = mayDropRayTracing && rayTracing.isOn(),
            .fixedScale = resolution.getFixedScale(),
            .output = resolution.getOutputSize(),
            .wholeScale = resolution.autoScaleFor(resolution.getOutputSize(), 1.f)};
}

// While a drop of the ray tracing is judged, Auto's scale may change with it,
// which is no choice.
bool AdaptiveQuality::haveChoicesChanged() const
{
    auto current = findChoices();

    if (triesWithoutRayTracing)
    {
        current.dropsRayTracing = choices.dropsRayTracing;
        current.wholeScale = choices.wholeScale;
    }

    return shares.empty() || current != choices;
}

// Returns whether that took back drops being tried.
bool AdaptiveQuality::followChoices()
{
    if (!haveChoicesChanged())
        return false;

    auto hasTakenBack = abandonDrops();

    if (hasTakenBack)
        report();

    choices = findChoices();
    restartGovernor();
    return hasTakenBack;
}

void AdaptiveQuality::restartGovernor()
{
    shares = listShares();

    auto drawn = resolution.getAutoShare();
    auto level = 0;

    for (auto index = 1; index < shares.size(); ++index)
        if (shares[index] <= drawn + sameScale)
            level = index;

    auto levelsBelow = choices.dropsRayTracing ? 1 : 0;
    auto settings = Blocks::QualityGovernor::Settings {};
    settings.numLevels = static_cast<int>(shares.size()) + levelsBelow;
    settings.startLevel = level + levelsBelow;

    // Only the app's own start loads anything.
    if (std::exchange(hasStarted, true))
        settings.pacing.startupMilliseconds = settings.pacing.settleMilliseconds;

    governor = Blocks::QualityGovernor {settings};

    if (choices.scales)
        resolution.setAutoShare(shares[level]);
}

Vector<float> AdaptiveQuality::listShares() const
{
    if (!choices.scales)
        return {1.f};

    const auto& output = resolution.getOutputSize();
    auto listed = Vector<float> {};
    auto lastScale = 0.f;

    for (const auto& choice: Blocks::renderResolutionChoices())
    {
        if (!choice.scale)
            continue;

        auto scale = resolution.autoScaleFor(output, *choice.scale);

        if (std::abs(scale - lastScale) > sameScale)
            listed.add(*choice.scale);

        lastScale = scale;
    }

    std::reverse(listed.begin(), listed.end());
    return listed;
}

void AdaptiveQuality::applyLevel()
{
    auto level = governor.getLevel();

    if (choices.dropsRayTracing)
    {
        switchRayTracing(level > 0);
        level = std::max(level - 1, 0);
    }

    if (choices.scales)
        resolution.setAutoShare(shares[level]);
}

void AdaptiveQuality::switchRayTracing(bool on)
{
    if (on != triesWithoutRayTracing)
        return;

    triesWithoutRayTracing = !on;
    droppedRayTracing = !on;

    if (on)
        rayTracing.turnOn();
    else
        rayTracing.turnOff();
}

void AdaptiveQuality::report() const
{
    const auto& measured = governor.getMeasured();
    eacp::Console::print(eacp::Strings::format(
        "Adaptive quality: {}; frames {:.1f} ms of {:.1f}, CPU {:.1f}, GPU {:.1f}",
        describe(),
        measured.interval,
        governor.getTargetMilliseconds(),
        measured.cpu,
        measured.gpu));
}

std::string AdaptiveQuality::describe() const
{
    if (!enabled)
        return "off";

    const auto& measured = governor.getMeasured();
    auto text = resolution.isAuto()
                    ? eacp::Strings::format(
                          "{}%", std::lround(resolution.getAutoShare() * 100.f))
                    : std::string {"fixed scale"};

    if (droppedRayTracing)
        text += ", RT off";

    if (measured.interval <= 0.0)
        return text + ", timing";

    return eacp::Strings::format("{}, {} ({})",
                                 text,
                                 limitName(governor.getLimit()),
                                 measured.gpu > 0.0 ? "GPU" : "display");
}
} // namespace EACPModels::Render
