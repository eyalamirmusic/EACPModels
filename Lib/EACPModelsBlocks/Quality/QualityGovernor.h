#pragma once

#include "../Common.h"

#include <optional>

namespace EACPModels::Blocks
{
// Picks a quality level, the highest the best, from what frames take. The
// levels mean whatever the game maps them to: shadow map size and filter,
// MSAA, render scale, mesh detail. A game feeds it one of two ways.
//
// addFrame(gpuMilliseconds), where the GPU's time is always reported: averaged
// over windows of frames, dropping a level when a window runs over budget
// (straight to 0 when it runs over budget * collapse), and climbing during the
// first windows while there is headroom. Once it has come down it never climbs
// again, so it cannot see-saw.
//
// addFrame(FrameTimes), for a view that draws continuously on any device: it
// holds the interval between frames to Pacing::targetMilliseconds, or to the
// display's refresh where that is slower. When frames come late the CPU's and
// the GPU's times say which is to blame; levels only drop for the GPU, and
// where neither explains it a drop that does not help is taken back. It climbs
// when the GPU's time, or a display that refreshes faster than the target,
// shows room for the next level. A display at the target hides how much room
// there is, so there a climb is a trial after a long steady time: it goes back
// at the first late window, and each failure doubles the wait for the next.
class QualityGovernor final
{
public:
    struct Pacing final
    {
        double targetMilliseconds = 1000.0 / 60.0;
        // Late: a window averages more than the target times this, so at a
        // target of one refresh, more than 6 in 100 are missed. A stutter
        // counts as one missed.
        double lateFactor = 1.06;

        int windowFrames = 60;
        int trialWindowFrames = 20;
        double windowMilliseconds = 1000.0;
        int minimumWindowFrames = 6;

        // Loading and its first frames, ignored.
        double startupMilliseconds = 3000.0;
        // A longer interval is a hidden tab or a stopped window.
        double gapMilliseconds = 1000.0;
        // Ignored after a change or a gap.
        int framesToSettle = 8;
        double settleMilliseconds = 250.0;

        // Late windows in a row before a drop; one is enough past the target
        // times farTooLateFactor.
        int lateWindowsToDrop = 2;
        double farTooLateFactor = 2.5;

        // Shares of the target. The next level up can cost almost twice as
        // much, so room for it is about half; up to trialShare a trial tells.
        // Past trialShare the GPU is what makes late frames late.
        double headroomShare = 0.52;
        double trialShare = 0.7;
        int steadyWindowsToClimb = 4;
        double trialWaitMilliseconds = 30000.0;
        int trialWindows = 3;

        // Drops without a shorter interval before giving up on dropping.
        int dropsWithoutHelp = 2;
    };

    struct Settings final
    {
        int numLevels = 3;
        // Unknown hardware starts low and climbs once it proves headroom.
        int startLevel = 0;
        double budgetMilliseconds = 25.0;
        double collapseFactor = 3.0;
        double headroomMilliseconds = 8.0;
        int windowFrames = 30;
        double windowMilliseconds = 1000.0;
        int minimumWindowFrames = 3;
        // Skipped after a change: the GPU still reports frames drawn before it.
        int framesToSettle = 5;
        int climbingWindows = 2;
        int windowsToDecide = 3;

        // For addFrame(FrameTimes), which reads only this and the levels.
        Pacing pacing;
    };

    // In milliseconds. 0 for a GPU that has reported nothing new.
    struct FrameTimes final
    {
        double interval = 0.0;
        double cpu = 0.0;
        double gpu = 0.0;
    };

    // What held the last window's frames up. Display: they come late while the
    // CPU and a GPU that reports its time wait, as on a screen saving power,
    // which counts as in time, though not for a trial. Unknown: nothing explains
    // it.
    enum class Limit
    {
        None,
        Cpu,
        Gpu,
        Display,
        Unknown
    };

    QualityGovernor() = default;
    explicit QualityGovernor(const Settings& settingsToUse);

    // Returns whether the level changed. Frames of 0 or less are ignored.
    bool addFrame(double gpuMilliseconds);
    bool addFrame(const FrameTimes& frame);

    int getLevel() const { return level; }
    int getNumLevels() const { return settings.numLevels; }

    // For a level that is not to be gone back to: those above keep their
    // meaning and move down by one.
    void removeLowestLevel();

    // The frames so far say nothing about those to come, as when what is drawn
    // changes by other means: they are dropped, and the next ones ignored as
    // after a change of level. Drops being tried are still judged against the
    // frames from before them.
    void restartTiming();

    // Whether levels were dropped to see if that helps, and may be taken back.
    // Where that ends without the level going back up, they helped, or the
    // GPU's time explains them.
    bool isTryingDrops() const { return attempt.has_value(); }

    // For a change by other means that would be mistaken for what the drops
    // did: takes back those being tried, which may be tried again at once.
    // Otherwise only restarts the timing. Returns whether the level changed.
    bool abandonDrops();

    // Steady for windowsToDecide windows in a row: worth saving.
    bool hasDecided() const;

    const Settings& getSettings() const { return settings; }

    // The rest is about addFrame(FrameTimes). Measured is the last window's
    // averages, all 0 before it; its GPU time is 0 where that is not reported
    // or not plausible.
    const FrameTimes& getMeasured() const { return measured; }
    Limit getLimit() const { return limit; }
    double getTargetMilliseconds() const;

    // 0 until frames have come at a steady rate a display could have.
    double getRefreshMilliseconds() const { return refreshMilliseconds; }

private:
    // Drops made without the interval getting shorter.
    struct Attempt final
    {
        int fromLevel = 0;
        double interval = 0.0;
        int drops = 0;
        bool triedLowest = false;
    };

    bool isPacedWindowFull() const;
    void clearPacedWindow();
    void settle();
    double takePacedWindow();
    void learnRefresh(const Vector<double>& sortedIntervals);
    Limit findLimit() const;

    bool answerOnTimeWindow(double windowMilliseconds);
    bool answerLateWindow(double windowMilliseconds);
    bool dropUnexplained();
    bool haveDropsHelped() const;
    bool giveUpDropping();
    bool takeBackDrops();
    bool climb();
    bool dropTo(int newLevel);
    void moveTo(int newLevel);
    void waitLonger();

    Settings settings;
    int level = settings.startLevel;
    int framesLeftToSettle = settings.framesToSettle;
    int framesInWindow = 0;
    double windowTotal = 0.0;
    int windowsSeen = 0;
    int steadyWindows = 0;
    bool hasComeDown = false;

    Vector<double> intervals;
    double intervalTotal = 0.0;
    double cpuTotal = 0.0;
    double gpuTotal = 0.0;
    int gpuFrames = 0;
    FrameTimes measured;
    Limit limit = Limit::None;
    double refreshMilliseconds = 0.0;
    bool hasSteadyPace = false;

    double startupLeft = settings.pacing.startupMilliseconds;
    int pacedFramesToSettle = 0;
    double millisecondsToSettle = 0.0;

    int onTimeWindows = 0;
    double onTimeMilliseconds = 0.0;
    int lateWindows = 0;
    int trialWindowsLeft = 0;
    bool hasClimbed = false;
    double waitFactor = 1.0;
    double holdLeft = 0.0;
    std::optional<Attempt> attempt;
};
} // namespace EACPModels::Blocks
