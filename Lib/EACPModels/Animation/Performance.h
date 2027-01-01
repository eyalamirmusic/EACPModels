#pragma once

#include "BodyFit.h"

#include <optional>

namespace EACPModels
{
// A stretch of a take, somewhere in a performance.
struct TakePhrase
{
    // Seconds of the performance.
    float timeOf(float takeTime) const { return start + secondsUntil(takeTime); }
    float secondsUntil(float takeTime) const;
    float getEnd() const { return timeOf(to); }

    // Where the performance is in the take, whatever the stretch.
    float takeTimeAt(float time) const { return from + (time - start) * pace; }

    // Both outlive the performance. Without the analysis (of the take as
    // performed) the phrase adds nothing to analysePerformance.
    const MotionTake* take = nullptr;
    const TakeAnalysis* analysis = nullptr;
    TakeSide side = TakeSide::AsPerformed;

    // Seconds of the take.
    float from = 0.f;
    float to = 0.f;

    // Seconds of the performance: the phrase starts to fade in at its start, and
    // is all there is a fade later.
    float start = 0.f;
    float fade = 0.25f;
    // Seconds of the take in each second of the performance.
    float pace = 1.f;

    // Where the phrase has the performer at its start. The way there from where
    // they are is spread over the fade. Without one the phrase goes on from
    // where they are.
    std::optional<Footing> mark {};
};

struct PhraseMoment
{
    // -1 in an empty performance.
    int phrase = -1;
    float takeTime = 0.f;
};

enum class PhraseFault
{
    // The phrase ran out before the next one starts, and its last pose is held.
    Held,
    // The phrase starts before the one before it has faded in.
    Overlapping,
    // The stretch is empty, runs backwards or leaves its take.
    OutsideTake,
    // The phrase starts after the performance has looped.
    OutsideLoop,
    // The mark is so far away that the feet slide while the phrase fades in.
    Sliding
};

struct PhraseProblem
{
    PhraseFault fault = PhraseFault::Held;
    int phrase = 0;
    // Seconds of the performance.
    TimeSpan time {};
    // For one that slides, over the ground.
    float distance = 0.f;
};

// Where to stand for a point of the body to be over a target.
struct Landing
{
    // For the phrase that leads there.
    Footing mark {};
    // The footing when it lands.
    Footing footing {};
    // How far the target is over the point then; below it if negative.
    float targetAbove = 0.f;
};

// One performer's movement, joined from stretches of takes. While a phrase fades
// in the one before plays on, past its own end if need be. Phrases are added in
// order of time, and each leaves all that is before its start as it was, so that
// two performers can be set against each other in turns.
//
// All in the world: the footings are the character's, scaled as it is.
class Performance
{
public:
    // Keeps the fit, which must outlive it.
    explicit Performance(const BodyFit& fitToUse, float characterScale = 1.f);

    // The first phrase stands on its mark, or at a footing of {}. A start before
    // the one of the last phrase is moved to it.
    void add(const TakePhrase& phrase);

    // Call it once all phrases are in: the first one then fades in from the last
    // across the seam. The loop closes without a slide if the last phrase ends
    // on the first one's mark. The time may then be anything.
    void loopOver(float length);

    int size() const { return phrases.size(); }
    const TakePhrase& getPhrase(int index) const { return phrases[index].phrase; }
    const BodyFit& getFit() const { return *fit; }

    // Zero unless it loops.
    float getLoopLength() const { return loopLength; }
    float getEnd() const;
    float getCharacterScale() const { return scale; }

    BodyMoment at(float time) const;

    // The phrase that makes up the most of the pose: from the middle of its fade
    // to the middle of the next one's.
    PhraseMoment leadAt(float time) const;

    // When the phrase leads. Goes on past the length of a loop for one that leads
    // across the seam.
    TimeSpan leadOf(int phrase) const;

    // Whether the phrase holds its last pose rather than play on into the next.
    bool runsOut(int phrase) const;

    BodyPlaces placesAt(float time) const;
    Vec3 placeAt(float time, const BodyPoint& point) const;

    // In order of the phrases. None for a performance that is fine as it is.
    Vector<PhraseProblem> findProblems() const;

    // The mark that puts the point over the target at contact, which is a time of
    // the phrase's take after its fade. The performer comes from the phrase's own
    // mark, or else from where they are at its start, and stops on that side of
    // the target; or, given a heading, stands with it at contact wherever that is.
    // The phrase does not have to be in the performance.
    Landing landingOf(const TakePhrase& phrase,
                      float contact,
                      const BodyPoint& point,
                      const Vec3& target,
                      std::optional<float> headingAtContact = {}) const;

private:
    struct PlacedPhrase
    {
        TakePhrase phrase {};
        Footing mark {};
        // Which way round each joint turns from the phrase before.
        Array<Quat, bodyJointCount> arcs {};
    };

    struct PhraseTime
    {
        int phrase = -1;
        float time = 0.f;
    };

    bool isInLoop(int index) const;
    int lastInLoop() const;
    float wrapped(float time) const;

    // The phrase before this one at the same moment, a loop later for the first.
    std::optional<PhraseTime> before(const PhraseTime& moment) const;
    // The phrase after this one, at its start.
    std::optional<PhraseTime> after(int index) const;
    PhraseTime latestFadedIn(float time, float partOfFade) const;

    float takeTimeOf(const PhraseTime& moment) const;
    BodyMoment performedAlone(const PhraseTime& moment) const;
    BodyMoment performedBefore(const PhraseTime& moment) const;
    BodyMoment performed(const PhraseTime& moment) const;
    void chooseArcs(int index);
    void findProblemsOf(int index, Vector<PhraseProblem>& problems) const;

    const BodyFit* fit = nullptr;
    float scale = 1.f;
    float loopLength = 0.f;
    // The full turns that the last phrase's heading ends ahead of the first's.
    float seamTurn = 0.f;
    Vector<PlacedPhrase> phrases;
};
} // namespace EACPModels
