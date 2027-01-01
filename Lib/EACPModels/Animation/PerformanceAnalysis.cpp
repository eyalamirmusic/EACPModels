#include "PerformanceAnalysis.h"

#include <algorithm>

namespace EACPModels
{
namespace
{
// Puts what one phrase's take does on the clock of the performance.
class PhraseReader
{
public:
    PhraseReader(const Performance& performanceToRead,
                 int phraseIndex,
                 PerformanceAnalysis& resultToFill)
        : performance(performanceToRead)
        , index(phraseIndex)
        , phrase(performance.getPhrase(phraseIndex))
        , lead(performance.leadOf(phraseIndex))
        , holdsItsEnd(performance.runsOut(phraseIndex))
        , result(resultToFill)
    {
    }

    void read(const TakeAnalysis& performed)
    {
        for (const auto& strike: performed.strikes)
            readStrike(strike);

        for (const auto& plant: performed.planted)
            readPlant(plant);

        for (const auto& still: performed.still)
        {
            if (auto time = onStage(still.time))
                addWithinLoop(result.still, still, *time);
        }
    }

private:
    void readStrike(const LimbStrike& strike)
    {
        auto played = lead;

        if (holdsItsEnd)
            played.end = std::min(played.end, phrase.getEnd());

        auto contact = phrase.timeOf(strike.contact);

        if (lead.getLength() <= 0.f || !played.contains(contact))
            return;

        auto seam = performance.getLoopLength();
        auto shift = seam > 0.f && contact >= seam ? seam : 0.f;
        auto timed = [&](float takeTime)
        {
            return std::clamp(phrase.timeOf(takeTime), played.start, played.end)
                   - shift;
        };

        auto performed = strike;
        performed.start = timed(strike.start);
        performed.peak = timed(strike.peak);
        performed.contact = timed(strike.contact);
        performed.end = timed(strike.end);
        performed.speed *= phrase.pace;

        auto end = BodyPoint {.joint = endJointOf(strike.limb)};
        result.strikes.add({.phrase = index,
                            .strike = performed,
                            .place = performance.placeAt(performed.contact, end)});
    }

    void readPlant(const PlantedFoot& plant)
    {
        auto time = onStage(plant.time);

        if (!time)
            return;

        auto settled = std::min(phrase.start + phrase.fade, time->end);
        auto middle = time->start + 0.5f * time->getLength();
        auto standing = plant;
        standing.place = performance.placeAt(
            std::max(middle, settled), performance.getFit().ballOf(plant.foot));
        addWithinLoop(result.planted, standing, *time);
    }

    std::optional<TimeSpan> onStage(const TimeSpan& inTake) const
    {
        if (holdsItsEnd && inTake.start >= phrase.to)
            return {};

        auto end = holdsItsEnd && inTake.end >= phrase.to
                       ? lead.end
                       : phrase.timeOf(inTake.end);
        auto time =
            TimeSpan {.start = std::max(phrase.timeOf(inTake.start), lead.start),
                      .end = std::min(end, lead.end)};

        if (time.getLength() <= 0.f)
            return {};

        return time;
    }

    template <typename Spanning>
    void addWithinLoop(Vector<Spanning>& all, Spanning part, const TimeSpan& time)
    {
        auto seam = performance.getLoopLength();
        part.time = time;

        if (seam <= 0.f || time.end <= seam)
        {
            all.add(part);
            return;
        }

        part.time.end = time.end - seam;
        part.time.start = std::max(time.start - seam, 0.f);
        all.add(part);

        if (time.start < seam)
        {
            part.time = {.start = time.start, .end = seam};
            all.add(part);
        }
    }

    const Performance& performance;
    int index;
    const TakePhrase& phrase;
    TimeSpan lead;
    bool holdsItsEnd;
    PerformanceAnalysis& result;
};

template <typename Spanning>
void sortBySpan(Vector<Spanning>& all)
{
    std::stable_sort(all.begin(),
                     all.end(),
                     [](const Spanning& a, const Spanning& b)
                     { return a.time.start < b.time.start; });
}
} // namespace

PerformanceAnalysis analysePerformance(const Performance& performance)
{
    auto result = PerformanceAnalysis {};

    for (int i = 0; i < performance.size(); ++i)
    {
        const auto& phrase = performance.getPhrase(i);

        if (phrase.take == nullptr || phrase.analysis == nullptr)
            continue;

        auto reader = PhraseReader {performance, i, result};
        reader.read(phrase.side == TakeSide::Mirrored ? mirrored(*phrase.analysis)
                                                      : *phrase.analysis);
    }

    std::stable_sort(result.strikes.begin(),
                     result.strikes.end(),
                     [](const PerformedStrike& a, const PerformedStrike& b)
                     { return a.strike.contact < b.strike.contact; });
    sortBySpan(result.planted);
    sortBySpan(result.still);
    return result;
}
} // namespace EACPModels
