#include "QualityGovernor.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace EACPModels::Blocks
{
QualityGovernor::QualityGovernor(const Settings& settingsToUse)
    : settings(settingsToUse)
    , level(settingsToUse.startLevel)
    , framesLeftToSettle(settingsToUse.framesToSettle)
{
}

bool QualityGovernor::addFrame(double gpuMilliseconds)
{
    if (gpuMilliseconds <= 0.0)
        return false;

    if (framesLeftToSettle > 0)
    {
        --framesLeftToSettle;
        return false;
    }

    windowTotal += gpuMilliseconds;
    ++framesInWindow;

    auto isWindowFull = framesInWindow >= settings.windowFrames
                        || (framesInWindow >= settings.minimumWindowFrames
                            && windowTotal >= settings.windowMilliseconds);

    if (!isWindowFull)
        return false;

    auto average = windowTotal / framesInWindow;
    windowTotal = 0.0;
    framesInWindow = 0;
    ++windowsSeen;

    auto isClimbing = !hasComeDown && windowsSeen <= settings.climbingWindows;
    auto next = level;

    if (average > settings.budgetMilliseconds * settings.collapseFactor)
        next = 0;
    else if (average > settings.budgetMilliseconds)
        next = level > 0 ? level - 1 : 0;
    else if (isClimbing && average < settings.headroomMilliseconds
             && level + 1 < settings.numLevels)
        next = level + 1;

    if (next == level)
    {
        ++steadyWindows;
        return false;
    }

    hasComeDown = hasComeDown || next < level;
    level = next;
    steadyWindows = 0;
    framesLeftToSettle = settings.framesToSettle;
    return true;
}

bool QualityGovernor::hasDecided() const
{
    return steadyWindows >= settings.windowsToDecide;
}

bool QualityGovernor::addFrame(const FrameTimes& frame)
{
    const auto& pacing = settings.pacing;

    if (frame.interval <= 0.0)
        return false;

    if (frame.interval > pacing.gapMilliseconds)
    {
        restartTiming();
        return false;
    }

    if (startupLeft > 0.0)
    {
        startupLeft -= frame.interval;
        return false;
    }

    if (pacedFramesToSettle > 0 || millisecondsToSettle > 0.0)
    {
        --pacedFramesToSettle;
        millisecondsToSettle -= frame.interval;
        return false;
    }

    intervals.add(frame.interval);
    intervalTotal += frame.interval;
    cpuTotal += frame.cpu;

    if (frame.gpu > 0.0)
    {
        gpuTotal += frame.gpu;
        ++gpuFrames;
    }

    if (!isPacedWindowFull())
        return false;

    auto windowMilliseconds = takePacedWindow();
    auto isLate = measured.interval > getTargetMilliseconds() * pacing.lateFactor;
    limit = isLate ? findLimit() : Limit::None;

    return isLate && limit != Limit::Display
               ? answerLateWindow(windowMilliseconds)
               : answerOnTimeWindow(windowMilliseconds);
}

double QualityGovernor::getTargetMilliseconds() const
{
    return std::max(settings.pacing.targetMilliseconds, refreshMilliseconds);
}

void QualityGovernor::removeLowestLevel()
{
    if (settings.numLevels <= 1)
        return;

    --settings.numLevels;
    level = std::max(level - 1, 0);

    if (attempt)
        attempt->fromLevel = std::max(attempt->fromLevel - 1, 0);
}

void QualityGovernor::restartTiming()
{
    lateWindows = 0;
    settle();
}

bool QualityGovernor::abandonDrops()
{
    if (attempt)
        return takeBackDrops();

    restartTiming();
    return false;
}

bool QualityGovernor::isPacedWindowFull() const
{
    const auto& pacing = settings.pacing;
    auto frames = static_cast<int>(intervals.size());
    auto wanted =
        trialWindowsLeft > 0 ? pacing.trialWindowFrames : pacing.windowFrames;

    return frames >= wanted
           || (frames >= pacing.minimumWindowFrames
               && intervalTotal >= pacing.windowMilliseconds);
}

void QualityGovernor::clearPacedWindow()
{
    intervals.clear();
    intervalTotal = 0.0;
    cpuTotal = 0.0;
    gpuTotal = 0.0;
    gpuFrames = 0;
}

void QualityGovernor::settle()
{
    clearPacedWindow();
    pacedFramesToSettle = settings.pacing.framesToSettle;
    millisecondsToSettle = settings.pacing.settleMilliseconds;
}

// Fills measured, counting no interval as longer than two of the usual ones: a
// stutter is not the pace, but refreshes missed regularly are. Returns how long
// the window took.
double QualityGovernor::takePacedWindow()
{
    constexpr auto fewestGpuFrames = 3;
    constexpr auto longestPlausibleGpuShare = 3.0;

    std::sort(intervals.begin(), intervals.end());

    auto frames = static_cast<int>(intervals.size());
    auto usual = std::max(intervals[frames / 2], getTargetMilliseconds());
    auto total = 0.0;

    for (auto interval: intervals)
        total += std::min(interval, usual * 2.0);

    measured = {.interval = total / frames, .cpu = cpuTotal / frames};

    if (gpuFrames >= std::min(fewestGpuFrames, frames))
        measured.gpu = gpuTotal / gpuFrames;

    if (measured.gpu > measured.interval * longestPlausibleGpuShare)
        measured.gpu = 0.0;

    learnRefresh(intervals);

    auto windowMilliseconds = intervalTotal;
    clearPacedWindow();
    return windowMilliseconds;
}

// Frames that all take as long as each other, and longer than the CPU and the
// GPU needed, are waiting for the display.
void QualityGovernor::learnRefresh(const Vector<double>& sortedIntervals)
{
    constexpr auto shortestRefresh = 3.5;
    constexpr auto longestRefresh = 21.5;
    constexpr auto tolerance = 0.15;
    constexpr auto shareAlike = 0.8;
    constexpr auto longestBusyShare = 0.8;

    auto frames = static_cast<int>(sortedIntervals.size());
    auto median = sortedIntervals[frames / 2];
    auto total = 0.0;
    auto alike = 0;

    for (auto interval: sortedIntervals)
    {
        if (std::abs(interval - median) > median * tolerance)
            continue;

        total += interval;
        ++alike;
    }

    auto refresh = total / alike;
    hasSteadyPace = alike >= frames * shareAlike;

    if (!hasSteadyPace || refresh < shortestRefresh || refresh > longestRefresh
        || std::max(measured.cpu, measured.gpu) > refresh * longestBusyShare)
        return;

    if (refreshMilliseconds <= 0.0 || refresh < refreshMilliseconds)
        refreshMilliseconds = refresh;
}

QualityGovernor::Limit QualityGovernor::findLimit() const
{
    constexpr auto cpuBusyShare = 0.85;
    constexpr auto paceTolerance = 1.2;

    auto target = getTargetMilliseconds();
    auto cpuIsBusy = measured.cpu > target * cpuBusyShare;

    if (measured.gpu > 0.0)
    {
        auto gpuIsBusy = measured.gpu > target * settings.pacing.trialShare;

        if (gpuIsBusy && measured.gpu > measured.cpu)
            return Limit::Gpu;

        if (cpuIsBusy)
            return Limit::Cpu;

        auto gpuIsIdle = measured.gpu <= target * settings.pacing.headroomShare;
        return gpuIsIdle || hasSteadyPace ? Limit::Display : Limit::Unknown;
    }

    // A frame the CPU finishes just after a refresh waits for the next one.
    auto refresh = refreshMilliseconds > 0.0 ? refreshMilliseconds : target;
    auto cpuPace = std::ceil(measured.cpu / refresh) * refresh;

    return cpuIsBusy && measured.interval <= cpuPace * paceTolerance
               ? Limit::Cpu
               : Limit::Unknown;
}

bool QualityGovernor::answerOnTimeWindow(double windowMilliseconds)
{
    const auto& pacing = settings.pacing;

    if (attempt && limit == Limit::Display && !haveDropsHelped())
        return giveUpDropping();

    lateWindows = 0;
    attempt.reset();
    holdLeft = std::max(holdLeft - windowMilliseconds, 0.0);
    ++onTimeWindows;
    onTimeMilliseconds += windowMilliseconds;

    if (trialWindowsLeft > 0)
    {
        --trialWindowsLeft;
        return false;
    }

    if (level + 1 >= settings.numLevels)
        return false;

    auto target = getTargetMilliseconds();
    auto cost = measured.gpu > 0.0 ? measured.gpu : measured.interval;
    auto hasHeadroom = cost <= target * pacing.headroomShare;
    auto mayHaveHeadroom =
        limit == Limit::None
        && (measured.gpu <= 0.0 || cost <= target * pacing.trialShare);

    if (hasHeadroom && onTimeWindows >= pacing.steadyWindowsToClimb * waitFactor)
        return climb();

    if (mayHaveHeadroom
        && onTimeMilliseconds >= pacing.trialWaitMilliseconds * waitFactor)
        return climb();

    return false;
}

bool QualityGovernor::answerLateWindow(double windowMilliseconds)
{
    const auto& pacing = settings.pacing;

    onTimeWindows = 0;
    onTimeMilliseconds = 0.0;
    ++lateWindows;

    if (trialWindowsLeft > 0)
        return dropTo(level - 1);

    if (limit == Limit::Cpu)
    {
        if (attempt && !haveDropsHelped())
            return giveUpDropping();

        attempt.reset();
        holdLeft = std::max(holdLeft - windowMilliseconds, 0.0);
        return false;
    }

    if (limit == Limit::Gpu)
    {
        holdLeft = 0.0;
        attempt.reset();
    }

    auto isFarTooLate =
        measured.interval > getTargetMilliseconds() * pacing.farTooLateFactor;

    if (lateWindows < pacing.lateWindowsToDrop && !isFarTooLate)
        return false;

    if (limit == Limit::Gpu)
        return dropTo(level - 1);

    if (holdLeft > 0.0)
    {
        holdLeft -= windowMilliseconds;
        return false;
    }

    return dropUnexplained();
}

bool QualityGovernor::dropUnexplained()
{
    if (attempt && haveDropsHelped())
        attempt.reset();

    if (attempt
        && (attempt->drops >= settings.pacing.dropsWithoutHelp || level == 0))
    {
        auto lowestMayHelp = measured.gpu <= 0.0 && level > 0;

        if (!lowestMayHelp || attempt->triedLowest)
            return giveUpDropping();

        attempt->triedLowest = true;
        return dropTo(0);
    }

    if (level == 0)
        return false;

    if (!attempt)
        attempt = Attempt {.fromLevel = level, .interval = measured.interval};

    ++attempt->drops;
    return dropTo(level - 1);
}

bool QualityGovernor::haveDropsHelped() const
{
    constexpr auto noticeablyShorter = 0.95;
    return measured.interval < attempt->interval * noticeablyShorter;
}

// Fewer pixels do not help, so they come back. The display may also be another
// one than before, so its refresh is learnt again.
bool QualityGovernor::giveUpDropping()
{
    holdLeft = settings.pacing.trialWaitMilliseconds * waitFactor;
    waitLonger();
    refreshMilliseconds = 0.0;
    return takeBackDrops();
}

bool QualityGovernor::takeBackDrops()
{
    auto levelBefore = attempt->fromLevel;
    auto changes = levelBefore != level;

    attempt.reset();
    moveTo(levelBefore);
    return changes;
}

bool QualityGovernor::climb()
{
    moveTo(level + 1);
    trialWindowsLeft = settings.pacing.trialWindows;
    hasClimbed = true;
    return true;
}

bool QualityGovernor::dropTo(int newLevel)
{
    if (newLevel < 0)
        return false;

    if (std::exchange(hasClimbed, false))
        waitLonger();

    moveTo(newLevel);
    return true;
}

void QualityGovernor::moveTo(int newLevel)
{
    level = newLevel;
    trialWindowsLeft = 0;
    onTimeWindows = 0;
    onTimeMilliseconds = 0.0;
    lateWindows = 0;
    settle();
}

void QualityGovernor::waitLonger()
{
    constexpr auto longestWaitFactor = 64.0;
    waitFactor = std::min(waitFactor * 2.0, longestWaitFactor);
}
} // namespace EACPModels::Blocks
