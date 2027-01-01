#include "CapturedFight.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace OverclockDemo
{
namespace
{
// Between the bones of two forearms whose sleeves touch.
constexpr auto forearmsApart = 0.085f;
constexpr auto mostHeightAbsorbed = 0.2f;
constexpr auto mostSlideHidden = 0.25f;
constexpr auto closeEnoughToHit = 0.01f;
constexpr auto fistClearOfHead = 0.16f;

int opponentOf(int fighter)
{
    return fighter == vesper ? warden : vesper;
}

std::string_view nameOfFighter(int fighter)
{
    return fighter == vesper ? "Vesper" : "Warden";
}

std::string_view nameOf(BlowOutcome outcome)
{
    switch (outcome)
    {
        case BlowOutcome::Blocked:
            return "blocked";
        case BlowOutcome::Landed:
            return "landed";
        case BlowOutcome::Missed:
            return "missed";
    }

    return {};
}

std::string_view nameOf(PhraseFault fault)
{
    switch (fault)
    {
        case PhraseFault::Held:
            return "runs out and is held";
        case PhraseFault::Overlapping:
            return "starts before the one before has faded in";
        case PhraseFault::OutsideTake:
            return "leaves its take";
        case PhraseFault::OutsideLoop:
            return "starts after the loop";
        case PhraseFault::Sliding:
            return "slides to its mark";
    }

    return {};
}

template <typename... Values>
std::string written(const char* format, Values... values)
{
    auto line = std::array<char, 320> {};
    std::snprintf(line.data(), line.size(), format, values...);
    return line.data();
}

double centimetres(float metres)
{
    return static_cast<double>(metres) * 100.0;
}

bool isHiddenSlide(const PhraseProblem& problem)
{
    return problem.fault == PhraseFault::Sliding
           && problem.distance <= mostSlideHidden;
}
} // namespace

CapturedFight::CapturedFight(std::shared_ptr<const Model> takeLibrary,
                             const Model& fightModel,
                             const Vector<CharacterStart>& characters)
    : library(std::move(takeLibrary))
    , script(*library, fightModel, characters)
{
    writeOpeningExchange(script);
    contacts = script.getContacts();

    for (int i = 0; i < rehearserCount; ++i)
    {
        const auto& performance = script.performanceOf(i);
        held.add(HeldFeet {performance, analysePerformance(performance), groundAt});
    }

    partContactsOfOneLimb();
    chooseWhereArmsMeet();
    aimContacts();
}

// A limb is done with one contact before it sets out for the next.
void CapturedFight::partContactsOfOneLimb()
{
    auto sides = Vector<ContactSide*> {};

    for (auto& contact: contacts)
    {
        sides.add(&contact.striker);

        if (contact.outcome == BlowOutcome::Blocked)
            sides.add(&contact.receiver);
    }

    for (auto* one: sides)
    {
        for (auto* next: sides)
        {
            auto& before = one->strike;
            auto& after = next->strike;

            if (one->fighter != next->fighter || before.limb != after.limb
                || before.contact >= after.contact)
                continue;

            auto between = std::lerp(before.contact, after.contact, 0.5f);
            before.end = std::min(before.end, between);
            after.start = std::max(after.start, between);
        }
    }
}

Vec3 CapturedFight::worldPlace(int fighter,
                               const BodyMoment& moment,
                               const BodyPoint& point) const
{
    const auto& performance = script.performanceOf(fighter);
    return moment.footing.toWorld(performance.getFit().placeOf(moment.body, point)
                                  * performance.getCharacterScale());
}

Vec3 CapturedFight::heldPlaceAt(int fighter,
                                float time,
                                const BodyPoint& point) const
{
    return worldPlace(fighter, held[fighter].at(time).moment, point);
}

Vec3 CapturedFight::placeAt(int fighter, float time, const BodyPoint& point) const
{
    return worldPlace(fighter, stagedAt(fighter, time).moment, point);
}

// Where the two forearms are nearest to each other as the takes have them.
void CapturedFight::chooseWhereArmsMeet()
{
    constexpr auto steps = 8;
    constexpr auto nearElbow = 0.5f;
    constexpr auto nearWrist = 0.95f;

    for (auto& contact: contacts)
    {
        if (contact.outcome != BlowOutcome::Blocked)
            continue;

        auto& striker = contact.striker;
        auto& blocker = contact.receiver;
        auto nearest = 1000.f;
        auto blowPoint = striker.point;
        auto guardPoint = blocker.point;

        for (int i = 0; i <= steps; ++i)
        {
            for (int j = 0; j <= steps; ++j)
            {
                auto along = [&](int step)
                {
                    return std::lerp(
                        nearElbow, nearWrist, static_cast<float>(step) / steps);
                };

                auto blow = fitOf(striker.fighter)
                                .alongLowerBoneOf(striker.strike.limb, along(i));
                auto guard = fitOf(blocker.fighter)
                                 .alongLowerBoneOf(blocker.strike.limb, along(j));
                auto apart =
                    length(heldPlaceAt(striker.fighter, contact.time, blow)
                           - heldPlaceAt(blocker.fighter, contact.time, guard));

                if (apart < nearest)
                {
                    nearest = apart;
                    blowPoint = blow;
                    guardPoint = guard;
                }
            }
        }

        striker.point = blowPoint;
        blocker.point = guardPoint;
    }
}

// The sleeves touch between the blow and the head it was meant for.
CapturedFight::Meeting CapturedFight::meetingOf(const CapturedContact& contact) const
{
    constexpr auto guardGives = 0.5f;

    const auto& striker = contact.striker;
    const auto& blocker = contact.receiver;
    auto along = [&](const ContactSide& side)
    {
        auto elbow = BodyPoint {.joint = side.point.joint};
        return normalize(heldPlaceAt(side.fighter, contact.time, side.point)
                         - heldPlaceAt(side.fighter, contact.time, elbow));
    };

    auto blow = heldPlaceAt(striker.fighter, contact.time, striker.point);
    auto guard = heldPlaceAt(blocker.fighter, contact.time, blocker.point);
    auto head =
        heldPlaceAt(blocker.fighter, contact.time, pointOf(BlowTarget::Head));
    auto across = normalize(cross(along(striker), along(blocker)));

    if (dot(across, head - blow) < 0.f)
        across = across * -1.f;

    auto closes = across * forearmsApart - (guard - blow);
    auto aside = across * -contact.parry;
    return {.blow = blow - closes * (1.f - guardGives) + aside,
            .guard = guard + closes * guardGives + aside};
}

// A blow is aimed at where the other is once their own arms have moved, which
// their aims decide in turn.
void CapturedFight::aimContacts()
{
    constexpr auto rounds = 4;

    for (int round = 0; round < rounds; ++round)
    {
        auto next = Array<Vector<AimOfContact>, rehearserCount> {};

        for (int i = 0; i < contacts.size(); ++i)
        {
            const auto& contact = contacts[i];
            const auto& striker = contact.striker;
            const auto& receiver = contact.receiver;

            if (contact.outcome == BlowOutcome::Missed)
                continue;

            auto aimAt = [&](const ContactSide& side, const Vec3& target)
            {
                next[side.fighter].add({.contact = i,
                                        .aim = {.strike = side.strike,
                                                .point = side.point,
                                                .target = target}});
            };

            if (contact.outcome == BlowOutcome::Blocked)
            {
                auto meeting = meetingOf(contact);
                aimAt(striker, meeting.blow);
                aimAt(receiver, meeting.guard);
            }
            else
            {
                aimAt(striker,
                      placeAt(receiver.fighter, contact.time, receiver.point));
            }
        }

        aims = next;
    }
}

StagedMoment CapturedFight::stagedAt(int fighter, float time) const
{
    constexpr auto watching = 0.75f;

    auto then = std::clamp(time, 0.f, script.getEnd());
    auto strikes = Vector<StrikeAim> {};

    for (const auto& aim: aims[fighter])
        strikes.add(aim.aim);

    auto gaze = Gaze {.target = heldPlaceAt(opponentOf(fighter), then, eyesPoint()),
                      .weight = watching};
    return EACPModels::stagedAt(held[fighter], then, strikes, gaze);
}

float CapturedFight::fistsAt(int fighter, float time) const
{
    constexpr auto loosely = 0.72f;

    auto closed = 0.f;

    for (const auto& contact: contacts)
    {
        for (const auto* side: {&contact.striker, &contact.receiver})
        {
            if (side->fighter == fighter && isHand(side->strike.limb)
                && side->strike.end > side->strike.start)
                closed = std::max(closed, aimWeightAt(side->strike, time));
        }
    }

    return std::lerp(loosely, 1.f, std::min(closed * 2.f, 1.f));
}

Vec3 CapturedFight::placeOf(int fighter, double seconds) const
{
    auto time = std::clamp(static_cast<float>(seconds), 0.f, script.getEnd());
    return script.performanceOf(fighter).at(time).footing.position;
}

CapturedMoment CapturedFight::momentOf(int fighter, double seconds) const
{
    auto time = std::clamp(static_cast<float>(seconds), 0.f, script.getEnd());
    auto staged = stagedAt(fighter, time).moment;
    auto placement =
        Placement {.position = staged.footing.position,
                   .heading = staged.footing.heading,
                   .scale = script.performanceOf(fighter).getCharacterScale()};
    placement.trail =
        clothTrail([&](double then) { return placeOf(fighter, then); }, seconds);
    return {.placement = placement,
            .body = staged.body,
            .fists = fistsAt(fighter, time)};
}

ContactResult CapturedFight::resultOf(int index) const
{
    const auto& contact = contacts[index];
    const auto& striker = contact.striker;
    const auto& receiver = contact.receiver;
    auto result = ContactResult {};
    auto natural = heldPlaceAt(striker.fighter, contact.time, striker.point);

    for (int fighter = 0; fighter < rehearserCount; ++fighter)
    {
        auto aimed = stagedAt(fighter, contact.time).aimed;

        for (int i = 0; i < aims[fighter].size(); ++i)
        {
            if (aims[fighter][i].contact == index)
                result.isCapped = result.isCapped || aimed[i].isCapped;
        }
    }

    auto hits = placeAt(striker.fighter, contact.time, striker.point);
    auto met = placeAt(receiver.fighter, contact.time, receiver.point);
    auto apart = length(hits - met);
    auto isBlocked = contact.outcome == BlowOutcome::Blocked;
    result.miss = isBlocked ? std::abs(apart - forearmsApart) : apart;
    result.blowMoved = length(hits - natural);
    result.blowRaised = hits.y - natural.y;

    if (isBlocked)
        result.guardMoved = length(
            met - heldPlaceAt(receiver.fighter, contact.time, receiver.point));

    auto end = endJointOf(striker.strike.limb);
    auto lower = *parentOf(end);
    auto placed = [&](BodyJoint joint)
    { return placeAt(striker.fighter, contact.time, {.joint = joint}); };
    auto root = placed(*parentOf(lower));
    auto middle = placed(lower);
    auto tip = placed(end);
    result.extension =
        length(tip - root) / (length(middle - root) + length(tip - middle));

    auto knuckles =
        fitOf(striker.fighter).knucklesOf(striker.strike.limb, fistReach);
    auto head = BodyPoint {.joint = BodyJoint::Head, .offset = {0.f, 0.07f, 0.f}};
    result.fistFromHead = 1000.f;

    if (!isBlocked)
        return result;

    for (auto time = striker.strike.start; time < striker.strike.end;
         time += 1.f / 30.f)
        result.fistFromHead =
            std::min(result.fistFromHead,
                     length(placeAt(striker.fighter, time, knuckles)
                            - placeAt(receiver.fighter, time, head)));

    return result;
}

std::string CapturedFight::findFaults() const
{
    auto faults = script.getFaults();

    for (int fighter = 0; fighter < rehearserCount; ++fighter)
    {
        for (const auto& problem: script.performanceOf(fighter).findProblems())
        {
            if (isHiddenSlide(problem))
                continue;

            faults +=
                written("\"%s\": %s's phrase %s at %.2f to %.2f s, %.0f cm\n",
                        std::string {script.beatOf(fighter, problem.phrase)}.c_str(),
                        std::string {nameOfFighter(fighter)}.c_str(),
                        std::string {nameOf(problem.fault)}.c_str(),
                        static_cast<double>(problem.time.start),
                        static_cast<double>(problem.time.end),
                        centimetres(problem.distance));
        }
    }

    for (int i = 0; i < contacts.size(); ++i)
    {
        const auto& contact = contacts[i];

        if (contact.outcome == BlowOutcome::Missed)
            continue;

        auto result = resultOf(i);

        if (result.fistFromHead < fistClearOfHead)
            faults += written("\"%s\": the blow at %.2f s is blocked, yet the fist "
                              "comes within %.0f cm of the head\n",
                              std::string {contact.beat}.c_str(),
                              static_cast<double>(contact.time),
                              centimetres(result.fistFromHead));

        if (result.isCapped || result.miss > closeEnoughToHit
            || std::abs(result.blowRaised) > mostHeightAbsorbed)
            faults += written("\"%s\": the blow at %.2f s is out of reach: %.1f cm "
                              "off, moved %.0f cm, raised %.0f cm\n",
                              std::string {contact.beat}.c_str(),
                              static_cast<double>(contact.time),
                              centimetres(result.miss),
                              centimetres(result.blowMoved),
                              centimetres(result.blowRaised));
    }

    return faults;
}

CapturedFight::FootDrift CapturedFight::driftOf(int fighter) const
{
    constexpr auto step = 1.f / 60.f;

    auto drift = FootDrift {};

    for (auto foot: {BodyLimb::LeftFoot, BodyLimb::RightFoot})
    {
        auto ball = fitOf(fighter).ballOf(foot);

        for (const auto& hold: held[fighter].holdsOf(foot))
        {
            auto until = std::min(hold.time.end, script.getEnd());

            for (auto time = std::max(hold.time.start, 0.f); time <= until;
                 time += step)
            {
                auto off = length(placeAt(fighter, time, ball) - hold.place);
                drift.furthest = std::max(drift.furthest, off);
                drift.standing += step;
            }
        }
    }

    return drift;
}

std::string CapturedFight::describe() const
{
    constexpr auto step = 1.f / 60.f;

    auto report = std::string {};

    for (int fighter = 0; fighter < rehearserCount; ++fighter)
    {
        const auto& performance = script.performanceOf(fighter);
        report += std::string {nameOfFighter(fighter)} + "'s phrases:\n";

        for (int i = 0; i < performance.size(); ++i)
        {
            const auto& phrase = performance.getPhrase(i);
            auto from = performance.at(phrase.start).footing.position;
            auto to = performance.at(phrase.getEnd()).footing.position;
            report += written(
                "  %5.2f to %5.2f s  %s %.2f-%.2f%s x%.2f  goes %.2f m  %s\n",
                static_cast<double>(phrase.start),
                static_cast<double>(phrase.getEnd()),
                std::string {script.takeOf(fighter, i)}.c_str(),
                static_cast<double>(phrase.from),
                static_cast<double>(phrase.to),
                phrase.side == TakeSide::Mirrored ? " mirrored" : "",
                static_cast<double>(phrase.pace),
                static_cast<double>(length(to - from)),
                std::string {script.beatOf(fighter, i)}.c_str());
        }

        auto drift = driftOf(fighter);
        auto sharpest = 0.f;
        auto sharpestAt = 0.f;
        auto sharpestJoint = BodyJoint::Pelvis;

        for (auto joint: bodyJoints())
        {
            auto point = BodyPoint {.joint = joint};
            auto before = placeAt(fighter, 0.f, point);
            auto here = placeAt(fighter, step, point);

            for (auto time = 2.f * step; time < script.getEnd(); time += step)
            {
                auto next = placeAt(fighter, time, point);
                auto change = length(next - here * 2.f + before) / step;
                before = here;
                here = next;

                if (change > sharpest)
                {
                    sharpest = change;
                    sharpestAt = time - step;
                    sharpestJoint = joint;
                }
            }
        }

        report +=
            written("  planted feet drift %.4f mm at most in %.1f s of standing; "
                    "the sharpest change of speed is %.1f m/s in a frame, %s "
                    "at %.2f s\n",
                    static_cast<double>(drift.furthest) * 1000.0,
                    static_cast<double>(drift.standing),
                    static_cast<double>(sharpest),
                    std::string {nodeNameOf(sharpestJoint)}.c_str(),
                    static_cast<double>(sharpestAt));
    }

    report += "Contacts:\n";

    for (int i = 0; i < contacts.size(); ++i)
    {
        const auto& contact = contacts[i];
        auto result = resultOf(i);
        auto blocks =
            contact.outcome == BlowOutcome::Blocked
                ? written(
                      " by the %s, moved %.0f cm, the fist %.0f cm from the head",
                      std::string {nameOf(contact.receiver.strike.limb)}.c_str(),
                      centimetres(result.guardMoved),
                      centimetres(result.fistFromHead))
                : std::string {};
        report +=
            written("  %5.2f s  %s: %s's %s %s%s; %.2f cm off%s, moved %.0f cm "
                    "(%.0f up), extended %.2f\n",
                    static_cast<double>(contact.time),
                    std::string {contact.beat}.c_str(),
                    std::string {nameOfFighter(contact.striker.fighter)}.c_str(),
                    std::string {nameOf(contact.striker.strike.limb)}.c_str(),
                    std::string {nameOf(contact.outcome)}.c_str(),
                    blocks.c_str(),
                    centimetres(result.miss),
                    result.isCapped ? ", CAPPED" : "",
                    centimetres(result.blowMoved),
                    centimetres(result.blowRaised),
                    static_cast<double>(result.extension));
    }

    auto faults = findFaults();
    return report + (faults.empty() ? "No faults\n" : "Faults:\n" + faults);
}
} // namespace OverclockDemo
