#include "FightScript.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace OverclockDemo
{
namespace
{
constexpr auto forearmHits = 0.8f;

int otherThan(int fighter)
{
    return fighter == vesper ? warden : vesper;
}

float headingTo(const Vec3& from, const Vec3& to)
{
    return std::atan2(to.x - from.x, to.z - from.z);
}

// Which way the face looks over a stretch, from the footing's heading.
float faceYawOver(const MotionTake& take, TakeSide side, float from, float to)
{
    constexpr auto samples = 8;

    auto ahead = Vec3 {};

    for (int i = 0; i <= samples; ++i)
    {
        auto time = std::lerp(from, to, static_cast<float>(i) / samples);
        auto head = take.at(time, side).body.turnOf(BodyJoint::Head);
        ahead = ahead + head * Vec3 {0.f, 0.f, 1.f};
    }

    return std::atan2(ahead.x, ahead.z);
}

// The heading at the phrase's start that has it face that way at a time.
float headingFrom(const TakePhrase& phrase, float takeTime, float heading)
{
    return heading - phrase.take->footingAt(takeTime, phrase.side).heading
           + phrase.take->footingAt(phrase.from, phrase.side).heading;
}

std::optional<LimbStrike>
    strikeNear(const TakeAnalysis& analysis, BodyLimb limb, float contact)
{
    constexpr auto nearEnough = 0.06f;

    auto found = std::optional<LimbStrike> {};
    auto nearest = nearEnough;

    for (const auto& strike: analysis.strikes)
    {
        auto away = std::abs(strike.contact - contact);

        if (strike.limb == limb && away <= nearest)
        {
            nearest = away;
            found = strike;
        }
    }

    return found;
}

// An arm that is up anyway comes to a blow and goes back as a sweep would.
LimbStrike guardAt(const TakeAnalysis& analysis, const Guard& guard)
{
    constexpr auto comes = 0.22f;
    constexpr auto goes = 0.3f;

    if (auto sweep = strikeNear(analysis, guard.limb, guard.contact))
        return *sweep;

    return {.limb = guard.limb,
            .kind = StrikeKind::Sweep,
            .start = guard.contact - comes,
            .peak = guard.contact,
            .contact = guard.contact,
            .end = guard.contact + goes};
}

LimbStrike timedAs(const TakePhrase& phrase, const LimbStrike& strike, float contact)
{
    auto result = strike;
    result.start = std::min(phrase.timeOf(strike.start), contact - 0.05f);
    result.peak = std::min(phrase.timeOf(strike.peak), contact);
    result.contact = contact;
    result.end = std::max(phrase.timeOf(strike.end), contact + 0.1f);
    return result;
}
} // namespace

BodyPoint pointOf(BlowTarget target)
{
    switch (target)
    {
        case BlowTarget::Head:
            return {BodyJoint::Head, {0.f, 0.07f, 0.1f}};
        case BlowTarget::Chin:
            return {BodyJoint::Head, {0.f, 0.f, 0.1f}};
        case BlowTarget::Chest:
            return {BodyJoint::UpperSpine, {0.f, 0.1f, 0.12f}};
        case BlowTarget::Belly:
            return {BodyJoint::LowerSpine, {0.f, 0.02f, 0.12f}};
    }

    return {};
}

std::string_view nameOf(BlowTarget target)
{
    switch (target)
    {
        case BlowTarget::Head:
            return "head";
        case BlowTarget::Chin:
            return "chin";
        case BlowTarget::Chest:
            return "chest";
        case BlowTarget::Belly:
            return "belly";
    }

    return {};
}

FightScript::FightScript(const Model& takeLibrary,
                         const Model& fightModel,
                         const Vector<CharacterStart>& characters)
    : library(takeLibrary)
{
    auto opening = fightAt(0.0);

    for (int i = 0; i < rehearserCount; ++i)
        performers.add(makeOwned<Performer>(
            BodyFit {library, fightModel, characters[i].firstNode},
            opening.characters[i].placement.scale));
}

void FightScript::fail(std::string_view beat, const std::string& reason)
{
    faults += "\"" + std::string {beat} + "\": " + reason + "\n";
}

const FightScript::NamedTake* FightScript::takeNamed(std::string_view beat,
                                                     std::string_view name)
{
    for (const auto& known: takes)
    {
        if (known->name == name)
            return known.get();
    }

    auto index = findAnimation(library, name);

    if (index < 0)
    {
        fail(beat, "there is no take " + std::string {name});
        return nullptr;
    }

    auto take = MotionTake {library, index};
    auto analysis = analyseTake(take);
    takes.add(makeOwned<NamedTake>(
        std::string {name}, take, analysis, mirrored(analysis)));
    return takes.back().get();
}

const Performance& FightScript::performanceOf(int fighter) const
{
    return performers[fighter]->performance;
}

std::string_view FightScript::beatOf(int fighter, int phrase) const
{
    return performers[fighter]->beats[phrase];
}

std::string_view FightScript::takeOf(int fighter, int phrase) const
{
    return performers[fighter]->takes[phrase]->name;
}

float FightScript::getEnd() const
{
    auto end = 0.f;

    for (const auto& performer: performers)
        end = std::max(end, performer->performance.getEnd());

    return end;
}

Vec3 FightScript::pelvisAt(int fighter, float time) const
{
    if (performanceOf(fighter).size() == 0)
        return fightAt(0.0).characters[fighter].placement.position;

    return performanceOf(fighter).at(time).footing.position;
}

Vec3 FightScript::shiftedIn(int fighter, float time, float closes) const
{
    auto place = pelvisAt(fighter, time);
    return place + normalize(pelvisAt(otherThan(fighter), time) - place) * closes;
}

int FightScript::add(std::string_view beat,
                     int fighter,
                     const NamedTake& take,
                     const TakePhrase& phrase)
{
    auto& performer = *performers[fighter];
    performer.performance.add(phrase);
    performer.beats.add(beat);
    performer.takes.add(&take);
    return performer.performance.size() - 1;
}

TakePhrase FightScript::phraseOf(const NamedTake& take,
                                 const MoveStretch& stretch,
                                 const LimbStrike& first,
                                 const LimbStrike& last,
                                 float time) const
{
    constexpr auto lead = 0.08f;
    constexpr auto follow = 0.2f;

    auto fading = stretch.fade * stretch.pace;
    auto sets = std::min(first.start - lead, first.contact - fading - lead);
    auto phrase = TakePhrase {.take = &take.take,
                              .analysis = &take.analysis,
                              .side = stretch.side,
                              .from = stretch.from.value_or(std::max(sets, 0.f)),
                              .to = stretch.to.value_or(std::min(
                                  last.end + follow, take.analysis.duration)),
                              .fade = stretch.fade,
                              .pace = stretch.pace};
    phrase.start = time - phrase.secondsUntil(first.contact);
    return phrase;
}

void FightScript::stand(std::string_view beat,
                        int fighter,
                        const MoveStretch& stretch,
                        float start,
                        const std::optional<Vec3>& mark)
{
    const auto* take = takeNamed(beat, stretch.take);

    if (take == nullptr)
        return;

    auto phrase = TakePhrase {.take = &take->take,
                              .analysis = &take->analysis,
                              .side = stretch.side,
                              .from = stretch.from.value_or(0.f),
                              .to = stretch.to.value_or(take->analysis.duration),
                              .start = start,
                              .fade = stretch.fade,
                              .pace = stretch.pace};
    auto place = mark.value_or(shiftedIn(fighter, start, stretch.closes));
    auto toOther = headingTo(place, pelvisAt(otherThan(fighter), start));
    auto face = faceYawOver(take->take, stretch.side, phrase.from, phrase.to);
    phrase.mark = Footing {.position = place, .heading = toOther - face};
    add(beat, fighter, *take, phrase);
}

void FightScript::step(std::string_view beat,
                       int fighter,
                       const MoveStretch& stretch,
                       float start,
                       StepWay way)
{
    constexpr auto halfTurn = eacp::Maths::pi;

    const auto* take = takeNamed(beat, stretch.take);

    if (take == nullptr)
        return;

    auto phrase = TakePhrase {.take = &take->take,
                              .analysis = &take->analysis,
                              .side = stretch.side,
                              .from = stretch.from.value_or(0.f),
                              .to = stretch.to.value_or(take->analysis.duration),
                              .start = start,
                              .fade = stretch.fade,
                              .pace = stretch.pace};
    auto place = pelvisAt(fighter, start);
    auto turned = way == StepWay::In     ? 0.f
                  : way == StepWay::Out  ? halfTurn
                  : way == StepWay::Left ? 0.5f * halfTurn
                                         : -0.5f * halfTurn;
    auto from = take->take.footingAt(phrase.from, phrase.side);
    auto to = take->take.footingAt(phrase.to, phrase.side);
    auto leads = from.toLocal(to.position);
    auto toOther = headingTo(place, pelvisAt(otherThan(fighter), start));
    phrase.mark =
        Footing {.position = place,
                 .heading = toOther + turned - std::atan2(leads.x, leads.z)};
    add(beat, fighter, *take, phrase);
}

void FightScript::defend(std::string_view beat,
                         int fighter,
                         const MoveStretch& stretch,
                         const Vector<Guard>& raised,
                         float time)
{
    const auto* take = takeNamed(beat, stretch.take);

    if (take == nullptr || raised.empty())
        return;

    const auto& analysis =
        stretch.side == TakeSide::Mirrored ? take->mirroredAnalysis : take->analysis;
    auto sweeps = Vector<LimbStrike> {};

    for (const auto& guard: raised)
        sweeps.add(guardAt(analysis, guard));

    // The guard may meet the blow before or after its sweep is at its furthest.
    sweeps[0].contact = raised[0].contact;
    auto phrase = phraseOf(*take, stretch, sweeps[0], sweeps.back(), time);
    auto place = shiftedIn(fighter, phrase.start, stretch.closes);
    auto toOther = headingTo(place, pelvisAt(otherThan(fighter), phrase.start));
    auto face = faceYawOver(take->take,
                            stretch.side,
                            raised[0].contact - 0.1f,
                            raised[0].contact + 0.1f);
    phrase.mark =
        Footing {.position = place,
                 .heading = headingFrom(phrase, raised[0].contact, toOther - face)};
    auto index = add(beat, fighter, *take, phrase);
    const auto& fit = performers[fighter]->fit;

    for (int i = 0; i < raised.size(); ++i)
    {
        auto met = phrase.timeOf(raised[i].contact);
        guards.add(
            {.side = {.fighter = fighter,
                      .phrase = index,
                      .point = fit.alongLowerBoneOf(raised[i].limb, forearmHits),
                      .strike = timedAs(phrase, sweeps[i], met)},
             .time = met,
             .parry = raised[i].parry});
    }
}

void FightScript::attack(std::string_view beat,
                         int fighter,
                         const MoveStretch& stretch,
                         const Vector<Blow>& blows,
                         float time)
{
    const auto* take = takeNamed(beat, stretch.take);

    if (take == nullptr || blows.empty())
        return;

    const auto& analysis =
        stretch.side == TakeSide::Mirrored ? take->mirroredAnalysis : take->analysis;
    const auto& fit = performers[fighter]->fit;
    auto strikes = Vector<LimbStrike> {};
    auto aimedBy = blows.size() - 1;

    for (int i = 0; i < blows.size(); ++i)
    {
        auto strike = strikeNear(analysis, blows[i].limb, blows[i].contact);

        if (!strike)
        {
            fail(beat,
                 "the take has no such strike near "
                     + std::to_string(blows[i].contact) + " s");
            return;
        }

        strikes.add(*strike);

        if (blows[i].outcome == BlowOutcome::Landed)
            aimedBy = i;
    }

    auto phrase = phraseOf(*take, stretch, strikes[0], strikes.back(), time);
    auto pointOfBlow = [&](int blow)
    {
        auto limb = blows[blow].limb;
        return isHand(limb) ? fit.knucklesOf(limb, fistReach) : fit.ballOf(limb);
    };

    auto other = otherThan(fighter);
    const auto& receiver = performanceOf(other);

    if (receiver.size() == 0)
    {
        fail(beat, "there is no one there yet");
        return;
    }

    auto lands = phrase.timeOf(strikes[aimedBy].contact);
    auto target = receiver.placeAt(lands, pointOf(blows[aimedBy].target));
    auto way = target - pelvisAt(fighter, phrase.start);
    target = target + normalize(Vec3 {way.x, 0.f, way.z}) * blows[aimedBy].past;
    auto landing = performanceOf(fighter).landingOf(
        phrase, strikes[aimedBy].contact, pointOfBlow(aimedBy), target);
    phrase.mark = landing.mark;
    auto index = add(beat, fighter, *take, phrase);

    for (int i = 0; i < blows.size(); ++i)
    {
        constexpr auto inTime = 0.08f;

        const auto& blow = blows[i];
        auto when = phrase.timeOf(strikes[i].contact);
        auto contact = CapturedContact {
            .beat = beat,
            .time = when,
            .outcome = blow.outcome,
            .strength = blow.strength,
            .striker = {.fighter = fighter,
                        .phrase = index,
                        .point = pointOfBlow(i),
                        .strike = timedAs(phrase, strikes[i], when)},
            .receiver = {.fighter = other,
                         .phrase = receiver.leadAt(when).phrase,
                         .point = pointOf(blow.target)}};

        if (blow.outcome == BlowOutcome::Blocked)
        {
            auto guard =
                std::find_if(guards.begin(),
                             guards.end(),
                             [&](const ReadyGuard& ready)
                             {
                                 return !ready.isUsed && ready.side.fighter == other
                                        && std::abs(ready.time - when) <= inTime;
                             });

            if (guard == guards.end())
            {
                fail(beat,
                     "no guard is up at " + std::to_string(when)
                         + " s to block with");
                continue;
            }

            guard->isUsed = true;
            contact.receiver = guard->side;
            contact.receiver.strike.contact = when;
            contact.striker.point = fit.alongLowerBoneOf(blow.limb, forearmHits);
            contact.parry = guard->parry;
        }

        contacts.add(contact);
    }
}
} // namespace OverclockDemo
