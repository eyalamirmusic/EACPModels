#include "Performance.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto fullTurn = 2.f * eacp::Maths::pi;

// Less than a frame.
constexpr auto unnoticedGap = 0.01f;

using JointTurns = Array<Quat, bodyJointCount>;

float easedShare(const TakePhrase& phrase, float time)
{
    if (phrase.fade <= 0.f)
        return 1.f;

    auto share = std::clamp((time - phrase.start) / phrase.fade, 0.f, 1.f);
    return share * share * (3.f - 2.f * share);
}

float fullTurnsBetween(float from, float to)
{
    return fullTurn * std::round((to - from) / fullTurn);
}

// Each joint against the one it hangs from, so that an elbow or a knee bends
// between its two angles on the way from one pose to the other.
JointTurns turnsOnParents(const BodyPose& body)
{
    auto result = JointTurns {};

    for (auto joint: bodyJoints())
    {
        auto parent = parentOf(joint);
        auto carrier = parent ? body.turnOf(*parent) : Quat {};
        result[static_cast<int>(joint)] = carrier.inverse() * body.turnOf(joint);
    }

    return result;
}

Quat shortestArc(const Quat& from, const Quat& to)
{
    auto arc = from.inverse() * to;
    return arc.w < 0.f ? Quat {-arc.x, -arc.y, -arc.z, -arc.w} : arc;
}

// Goes round the way that chosen does, which is the short way but for joints
// that pass half a turn apart during a fade: those must not flip.
Quat turnedAlong(const Quat& from, const Quat& to, const Quat& chosen, float share)
{
    auto arc = from.inverse() * to;

    if (dot(arc, chosen) < 0.f)
        arc = {-arc.x, -arc.y, -arc.z, -arc.w};

    auto axis = arc.xyz();
    auto angle = 2.f * std::atan2(length(axis), arc.w);
    return normalize(from * Quat::fromAxisAngle(axis, angle * share));
}

BodyMoment blendedMoments(const BodyMoment& from,
                          const BodyMoment& to,
                          const JointTurns& arcs,
                          float share)
{
    auto result = BodyMoment {
        .footing = {
            .position = lerp(from.footing.position, to.footing.position, share),
            .heading = std::lerp(from.footing.heading, to.footing.heading, share)}};
    result.body.pelvis = lerp(from.body.pelvis, to.body.pelvis, share);

    auto fromTurns = turnsOnParents(from.body);
    auto toTurns = turnsOnParents(to.body);

    for (auto joint: bodyJoints())
    {
        auto index = static_cast<int>(joint);
        auto turn =
            turnedAlong(fromTurns[index], toTurns[index], arcs[index], share);
        auto parent = parentOf(joint);
        result.body.turnOf(joint) =
            parent ? normalize(result.body.turnOf(*parent) * turn) : turn;
    }

    return result;
}

bool isInsideTake(const TakePhrase& phrase)
{
    return phrase.take != nullptr && phrase.pace > 0.f && phrase.to > phrase.from
           && phrase.from >= -unnoticedGap
           && phrase.to <= phrase.take->getDuration() + unnoticedGap;
}

float distanceAcrossGround(const Vec3& from, const Vec3& to)
{
    return std::hypot(to.x - from.x, to.z - from.z);
}

float headingAlong(const Vec3& way)
{
    return std::atan2(way.x, way.z);
}

// Facing so that the place is straight between the performer and the target when
// the performer stops short of it on their way.
float headingToReach(const Vec3& place, const Vec3& target, const Footing& coming)
{
    constexpr auto closest = 1e-4f;

    if (std::hypot(place.x, place.z) < closest
        || distanceAcrossGround(coming.position, target) < closest)
        return coming.heading;

    return headingAlong(target - coming.position) - headingAlong(place);
}

Footing footingWithPlaceOver(const Vec3& target,
                             const Vec3& place,
                             float heading,
                             float ground)
{
    auto fromFeet = Footing {.heading = heading}.toWorld(place);
    return {.position = {target.x - fromFeet.x, ground, target.z - fromFeet.z},
            .heading = heading};
}

// The start from which travelledFrom arrives at end.
Footing startOfTravel(const Footing& end,
                      const Footing& from,
                      const Footing& to,
                      float scale)
{
    auto start = Footing {.heading = end.heading + from.heading - to.heading};
    start.position = end.position - travelledFrom(start, from, to, scale).position;
    return start;
}
} // namespace

float TakePhrase::secondsUntil(float takeTime) const
{
    return pace > 0.f ? (takeTime - from) / pace : 0.f;
}

Performance::Performance(const BodyFit& fitToUse, float characterScale)
    : fit(&fitToUse)
    , scale(characterScale)
{
}

void Performance::add(const TakePhrase& phrase)
{
    auto length = loopLength;
    loopLength = 0.f;

    auto index = phrases.size();
    phrases.add({.phrase = phrase, .mark = phrase.mark.value_or(Footing {})});

    if (index > 0)
    {
        auto& placed = phrases[index];
        auto& start = placed.phrase.start;
        start = std::max(start, phrases[index - 1].phrase.start);

        auto standing = performedBefore({.phrase = index, .time = start}).footing;

        if (phrase.mark)
            placed.mark.heading +=
                fullTurnsBetween(placed.mark.heading, standing.heading);
        else
            placed.mark = standing;

        chooseArcs(index);
    }

    if (length > 0.f)
        loopOver(length);
}

void Performance::loopOver(float length)
{
    loopLength = std::max(length, 0.f);
    seamTurn = 0.f;

    if (phrases.empty() || loopLength <= 0.f)
        return;

    const auto& first = phrases[0];
    auto arriving = performedBefore({.phrase = 0, .time = first.phrase.start});
    seamTurn = fullTurnsBetween(first.mark.heading, arriving.footing.heading);
    chooseArcs(0);
}

float Performance::getEnd() const
{
    if (loopLength > 0.f)
        return loopLength;

    return phrases.empty() ? 0.f : phrases.back().phrase.getEnd();
}

bool Performance::isInLoop(int index) const
{
    return loopLength <= 0.f || phrases[index].phrase.start < loopLength;
}

int Performance::lastInLoop() const
{
    auto last = phrases.size() - 1;

    while (last > 0 && !isInLoop(last))
        --last;

    return last;
}

float Performance::wrapped(float time) const
{
    if (loopLength <= 0.f)
        return time;

    auto into = std::fmod(time, loopLength);
    return into < 0.f ? into + loopLength : into;
}

std::optional<Performance::PhraseTime>
    Performance::before(const PhraseTime& moment) const
{
    if (moment.phrase > 0)
        return PhraseTime {.phrase = moment.phrase - 1, .time = moment.time};

    if (loopLength <= 0.f)
        return {};

    return PhraseTime {.phrase = lastInLoop(), .time = moment.time + loopLength};
}

std::optional<Performance::PhraseTime> Performance::after(int index) const
{
    if (index < lastInLoop())
        return PhraseTime {.phrase = index + 1,
                           .time = phrases[index + 1].phrase.start};

    if (loopLength <= 0.f)
        return {};

    return PhraseTime {.phrase = 0, .time = phrases[0].phrase.start + loopLength};
}

Performance::PhraseTime Performance::latestFadedIn(float time,
                                                   float partOfFade) const
{
    for (int i = lastInLoop(); i >= 0; --i)
    {
        const auto& phrase = phrases[i].phrase;

        if (phrase.start + partOfFade * phrase.fade <= time)
            return {.phrase = i, .time = time};
    }

    if (time < loopLength)
        return latestFadedIn(time + loopLength, partOfFade);

    return {.phrase = 0, .time = time};
}

bool Performance::runsOut(int phrase) const
{
    auto next = after(phrase);
    return !next || next->time > phrases[phrase].phrase.getEnd() + unnoticedGap;
}

float Performance::takeTimeOf(const PhraseTime& moment) const
{
    const auto& phrase = phrases[moment.phrase].phrase;

    if (phrase.take == nullptr)
        return 0.f;

    auto time = std::max(phrase.takeTimeAt(moment.time), phrase.from);

    if (runsOut(moment.phrase))
        time = std::min(time, phrase.to);

    return std::clamp(time, 0.f, phrase.take->getDuration());
}

BodyMoment Performance::performedAlone(const PhraseTime& moment) const
{
    const auto& [phrase, mark, arcs] = phrases[moment.phrase];

    if (phrase.take == nullptr)
        return {.footing = mark};

    auto result = phrase.take->at(takeTimeOf(moment), phrase.side);
    result.footing = travelledFrom(mark,
                                   phrase.take->footingAt(phrase.from, phrase.side),
                                   result.footing,
                                   fit->getTravelScale() * scale);
    return result;
}

BodyMoment Performance::performedBefore(const PhraseTime& moment) const
{
    auto previous = before(moment);

    if (!previous)
        return performedAlone(moment);

    auto result = performed(*previous);

    if (moment.phrase == 0)
        result.footing.heading -= seamTurn;

    return result;
}

BodyMoment Performance::performed(const PhraseTime& moment) const
{
    const auto& placed = phrases[moment.phrase];
    auto alone = performedAlone(moment);
    auto share = easedShare(placed.phrase, moment.time);

    if (share >= 1.f || !before(moment))
        return alone;

    return blendedMoments(performedBefore(moment), alone, placed.arcs, share);
}

void Performance::chooseArcs(int index)
{
    auto& placed = phrases[index];
    auto middle = PhraseTime {
        .phrase = index, .time = placed.phrase.start + 0.5f * placed.phrase.fade};
    auto from = turnsOnParents(performedBefore(middle).body);
    auto to = turnsOnParents(performedAlone(middle).body);

    for (int i = 0; i < bodyJointCount; ++i)
        placed.arcs[i] = shortestArc(from[i], to[i]);
}

BodyMoment Performance::at(float time) const
{
    if (phrases.empty())
        return {};

    return performed(latestFadedIn(wrapped(time), 0.f));
}

PhraseMoment Performance::leadAt(float time) const
{
    if (phrases.empty())
        return {};

    auto leading = latestFadedIn(wrapped(time), 0.5f);
    return {.phrase = leading.phrase, .takeTime = takeTimeOf(leading)};
}

TimeSpan Performance::leadOf(int phrase) const
{
    auto middleOfFade = [&](const PhraseTime& started)
    { return started.time + 0.5f * phrases[started.phrase].phrase.fade; };

    auto start = phrases[phrase].phrase.start;

    if (!isInLoop(phrase))
        return {.start = start, .end = start};

    if (phrase > 0 || loopLength > 0.f)
        start = middleOfFade({.phrase = phrase, .time = start});

    auto next = after(phrase);
    auto end = next ? middleOfFade(*next) : getEnd();
    return {.start = start, .end = std::max(start, end)};
}

BodyPlaces Performance::placesAt(float time) const
{
    auto moment = at(time);
    auto result = fit->placesOf(moment.body);

    for (auto& place: result.places)
        place = moment.footing.toWorld(place * scale);

    return result;
}

Vec3 Performance::placeAt(float time, const BodyPoint& point) const
{
    auto moment = at(time);
    return moment.footing.toWorld(fit->placeOf(moment.body, point) * scale);
}

void Performance::findProblemsOf(int index, Vector<PhraseProblem>& problems) const
{
    constexpr auto shortestSlide = 0.2f;

    const auto& [phrase, mark, arcs] = phrases[index];
    auto fading =
        TimeSpan {.start = phrase.start, .end = phrase.start + phrase.fade};

    if (!isInsideTake(phrase))
        problems.add({.fault = PhraseFault::OutsideTake,
                      .phrase = index,
                      .time = {.start = phrase.start, .end = phrase.getEnd()}});

    if (!isInLoop(index))
    {
        problems.add({.fault = PhraseFault::OutsideLoop,
                      .phrase = index,
                      .time = {.start = phrase.start, .end = phrase.getEnd()}});
        return;
    }

    auto started = PhraseTime {.phrase = index, .time = phrase.start};

    if (auto previous = before(started))
    {
        const auto& earlier = phrases[previous->phrase].phrase;
        auto fadingFor = earlier.start + earlier.fade - previous->time;

        if (fadingFor > 0.f || previous->time <= earlier.start)
            problems.add({.fault = PhraseFault::Overlapping,
                          .phrase = index,
                          .time = {.start = phrase.start,
                                   .end = phrase.start + std::max(fadingFor, 0.f)}});

        auto distance = distanceAcrossGround(
            performedBefore(started).footing.position, mark.position);

        if (distance > shortestSlide)
            problems.add({.fault = PhraseFault::Sliding,
                          .phrase = index,
                          .time = fading,
                          .distance = distance});
    }

    if (auto next = after(index); next && runsOut(index))
        problems.add({.fault = PhraseFault::Held,
                      .phrase = index,
                      .time = {.start = phrase.getEnd(), .end = next->time}});
}

Vector<PhraseProblem> Performance::findProblems() const
{
    auto problems = Vector<PhraseProblem> {};

    for (int i = 0; i < phrases.size(); ++i)
        findProblemsOf(i, problems);

    return problems;
}

Landing Performance::landingOf(const TakePhrase& phrase,
                               float contact,
                               const BodyPoint& point,
                               const Vec3& target,
                               std::optional<float> headingAtContact) const
{
    auto coming = phrase.mark.value_or(at(phrase.start).footing);

    if (phrase.take == nullptr)
        return {.mark = coming, .footing = coming};

    auto moment = phrase.take->at(contact, phrase.side);
    auto place = fit->placeOf(moment.body, point) * scale;
    auto heading = headingAtContact.value_or(headingToReach(place, target, coming));
    auto landed = footingWithPlaceOver(target, place, heading, coming.position.y);

    return {.mark = startOfTravel(landed,
                                  phrase.take->footingAt(phrase.from, phrase.side),
                                  moment.footing,
                                  fit->getTravelScale() * scale),
            .footing = landed,
            .targetAbove = target.y - landed.position.y - place.y};
}
} // namespace EACPModels
