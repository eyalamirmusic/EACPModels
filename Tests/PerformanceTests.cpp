#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto frame = 1.f / 60.f;

const Model& performedLibrary()
{
    static const auto model = importGltf(ownAsset("OverclockMoves.glb")).model;
    check(model.has_value());
    return *model;
}

const MotionTake& performedTake(const std::string& name)
{
    static auto known = std::map<std::string, MotionTake> {};
    auto found = known.find(name);

    if (found == known.end())
    {
        auto index = findAnimation(performedLibrary(), name);
        check(index >= 0);
        found = known.emplace(name, MotionTake {performedLibrary(), index}).first;
    }

    return found->second;
}

const TakeAnalysis& performedAnalysis(const std::string& name)
{
    static auto known = std::map<std::string, TakeAnalysis> {};

    if (!known.contains(name))
        known[name] = analyseTake(performedTake(name));

    return known[name];
}

const BodyFit& performerFit()
{
    static const auto fit = BodyFit {performedLibrary(), performedLibrary()};
    return fit;
}

// Longer legs, arms and trunk, each by its own amount.
const Model& lankyModel()
{
    static const auto lanky = []
    {
        auto model = performedLibrary();

        for (auto joint: bodyJoints())
        {
            auto& local = model.nodes[findNode(model, nodeNameOf(joint))].local;
            local.translation =
                local.translation * (1.1f + 0.01f * static_cast<float>(joint));
        }

        return model;
    }();

    return lanky;
}

const BodyFit& lankyFit()
{
    static const auto fit = BodyFit {performedLibrary(), lankyModel()};
    return fit;
}

TakePhrase phraseOf(const std::string& name, float from, float to, float start)
{
    return {.take = &performedTake(name), .from = from, .to = to, .start = start};
}

Vec3 aheadOf(const Footing& footing)
{
    return Footing {.heading = footing.heading}.toWorld({0.f, 0.f, 1.f});
}

void checkSameFooting(const Footing& a, const Footing& b, float allowed = 1e-4f)
{
    check(near(a.position, b.position, allowed));
    check(near(aheadOf(a), aheadOf(b), allowed));
}

void checkSameBody(const BodyPose& a, const BodyPose& b)
{
    check(near(a.pelvis, b.pelvis, 1e-4f));

    for (auto joint: bodyJoints())
        check(std::abs(dot(a.turnOf(joint), b.turnOf(joint))) > 0.99999f);
}

// The footing, the way it faces and every joint in the world.
Vector<Vec3> whereAllIs(const Performance& performance, float time)
{
    auto footing = performance.at(time).footing;
    auto all = Vector<Vec3> {footing.position, aheadOf(footing)};

    for (const auto& place: performance.placesAt(time).places)
        all.add(place);

    return all;
}

void checkMovesWithoutJumps(const Performance& performance, float from, float to)
{
    constexpr auto growth = 2.f;
    constexpr auto slack = 0.008f;

    auto samples = Vector<Vector<Vec3>> {};

    for (auto time = from; time <= to; time += frame)
        samples.add(whereAllIs(performance, time));

    for (int i = 1; i + 2 < samples.size(); ++i)
    {
        for (int part = 0; part < samples[i].size(); ++part)
        {
            auto moved = [&](int at)
            { return length(samples[at + 1][part] - samples[at][part]); };
            check(moved(i) <= growth * std::max(moved(i - 1), moved(i + 1)) + slack);
        }
    }
}

const LimbStrike& firstStrike(const TakeAnalysis& analysis, bool byHand)
{
    auto found = std::find_if(analysis.strikes.begin(),
                              analysis.strikes.end(),
                              [&](const LimbStrike& strike)
                              {
                                  return isHand(strike.limb) == byHand
                                         && strike.kind == StrikeKind::Strike
                                         && strike.contact > 1.f;
                              });
    check(found != analysis.strikes.end());
    return *found;
}

int countFaults(const Performance& performance, PhraseFault fault)
{
    auto problems = performance.findProblems();
    return static_cast<int>(std::count_if(problems.begin(),
                                          problems.end(),
                                          [&](const PhraseProblem& problem)
                                          { return problem.fault == fault; }));
}
} // namespace

auto tPerformanceJoins = test("Performance/joinsPhrasesWithoutJumps") = []
{
    for (auto isMarked: {false, true})
    {
        auto performance = Performance {performerFit()};
        auto add = [&](TakePhrase phrase)
        {
            if (isMarked && performance.size() > 0)
                phrase.mark = Footing {
                    .position = performance.at(phrase.start).footing.position
                                + Vec3 {0.12f, 0.f, -0.1f},
                    .heading = performance.at(phrase.start).footing.heading + 6.6f};

            performance.add(phrase);
        };

        add(phraseOf("cmu_14_01", 2.f, 3.f, 0.f));
        add(phraseOf("cmu_135_04", 1.5f, 2.5f, 1.f));
        auto mirroredPart = phraseOf("cmu_144_07", 2.f, 3.2f, 2.f);
        mirroredPart.side = TakeSide::Mirrored;
        mirroredPart.pace = 1.2f;
        add(mirroredPart);
        add(phraseOf("cmu_07_01", 0.5f, 1.5f, 3.f));

        for (auto join: {1.f, 2.f, 3.f})
            checkMovesWithoutJumps(performance, join - 0.1f, join + 0.4f);

        check(performance.findProblems().empty());
    }
};

auto tPerformanceTurnsAround = test("Performance/fadesBetweenOppositePoses") = []
{
    auto performance = Performance {performerFit()};
    performance.add(phraseOf("cmu_90_16", 0.5f, 1.5f, 0.f));

    for (int i = 1; i <= 4; ++i)
    {
        auto from = 1.f + 0.6f * static_cast<float>(i);
        performance.add(phraseOf("cmu_90_16", from, from + 0.5f, 0.5f + 0.5f * i));
        checkMovesWithoutJumps(
            performance, 0.45f + 0.5f * i, 0.5f + 0.5f * i + 0.3f);
    }
};

auto tPerformanceContinues = test("Performance/goesOnFromWhereThePhraseBefore") = []
{
    auto alone = Performance {performerFit()};
    auto first = phraseOf("cmu_07_01", 0.f, 1.5f, 1.f);
    first.mark = Footing {.position = {3.f, 0.f, -1.f}, .heading = 0.7f};
    alone.add(first);
    auto standing = alone.at(2.5f);
    checkSameFooting(alone.at(1.f).footing, *first.mark);
    checkSameFooting(alone.at(0.f).footing, *first.mark);

    auto joined = alone;
    joined.add(phraseOf("cmu_14_01", 2.f, 3.f, 2.5f));
    checkSameFooting(joined.at(2.5f).footing, standing.footing);
    checkSameBody(joined.at(2.5f).body, standing.body);
    checkSameFooting(joined.at(2.4f).footing, alone.at(2.4f).footing);

    const auto& take = performedTake("cmu_14_01");
    checkSameFooting(
        joined.at(2.9f).footing,
        travelledFrom(standing.footing, take.footingAt(2.f), take.footingAt(2.4f)));

    auto marked = alone;
    auto second = phraseOf("cmu_14_01", 2.f, 3.f, 2.5f);
    second.mark =
        Footing {.position = standing.footing.position + Vec3 {0.4f, 0.f, 0.3f},
                 .heading = standing.footing.heading + 0.5f};
    marked.add(second);
    checkSameFooting(marked.at(2.5f).footing, standing.footing);
    checkSameFooting(
        marked.at(2.75f).footing,
        travelledFrom(*second.mark, take.footingAt(2.f), take.footingAt(2.25f)));
    checkSameBody(marked.at(2.75f).body, take.at(2.25f).body);
};

auto tPerformancePace = test("Performance/pacesAndMirrorsItsPhrases") = []
{
    auto phrase = phraseOf("cmu_07_01", 0.5f, 2.5f, 1.f);
    auto plain = Performance {performerFit()};
    plain.add(phrase);

    auto hurried = Performance {performerFit()};
    phrase.pace = 2.f;
    hurried.add(phrase);
    check(near(hurried.getEnd(), 2.f));

    auto swapped = Performance {performerFit()};
    phrase.pace = 1.f;
    phrase.side = TakeSide::Mirrored;
    swapped.add(phrase);

    for (auto into: {0.f, 0.6f, 1.3f, 2.f})
    {
        auto wanted = plain.at(1.f + into);
        auto fast = hurried.at(1.f + 0.5f * into);
        checkSameFooting(fast.footing, wanted.footing);
        checkSameBody(fast.body, wanted.body);

        auto other = swapped.at(1.f + into);
        checkSameFooting(other.footing, mirrored(wanted.footing));
        checkSameBody(other.body, mirrored(wanted.body));
    }

    check(length(plain.at(3.f).footing.position) > 1.f);
};

auto tPerformanceProblems = test("Performance/reportsWhatIsWrong") = []
{
    auto performance = Performance {performerFit()};
    performance.add(phraseOf("cmu_14_01", 2.f, 3.f, 0.f));
    performance.add(phraseOf("cmu_14_01", 3.f, 4.f, 1.f));
    check(performance.findProblems().empty());
    check(performance.runsOut(1));

    auto held = performance;
    held.add(phraseOf("cmu_14_01", 4.f, 5.f, 2.5f));
    auto problems = held.findProblems();
    check(problems.size() == 1);
    check(problems[0].fault == PhraseFault::Held);
    check(problems[0].phrase == 1);
    check(near(problems[0].time.start, 2.f));
    check(near(problems[0].time.end, 2.5f));
    checkSameBody(held.at(2.4f).body, performedTake("cmu_14_01").at(4.f).body);

    auto crowded = performance;
    crowded.add(phraseOf("cmu_14_01", 4.f, 5.f, 1.1f));
    check(countFaults(crowded, PhraseFault::Overlapping) == 1);
    checkMovesWithoutJumps(crowded, 0.9f, 1.5f);

    auto outside = performance;
    outside.add(phraseOf("cmu_14_01", 4.f, 5000.f, 2.f));
    check(countFaults(outside, PhraseFault::OutsideTake) == 1);

    auto sliding = performance;
    auto far = phraseOf("cmu_14_01", 4.f, 5.f, 2.f);
    far.mark = Footing {.position = {5.f, 0.f, 0.f}};
    sliding.add(far);
    check(countFaults(sliding, PhraseFault::Sliding) == 1);
    check(sliding.findProblems()[0].distance > 3.f);

    performance.loopOver(0.9f);
    check(countFaults(performance, PhraseFault::OutsideLoop) == 1);
};

auto tPerformanceLoops = test("Performance/loopsWithoutASeam") = []
{
    constexpr auto length = 4.f;

    auto performance = Performance {performerFit()};
    auto opening = phraseOf("cmu_14_01", 5.f, 7.f, 0.f);
    opening.mark = Footing {.position = {1.f, 0.f, 2.f}, .heading = 0.4f};
    performance.add(opening);

    auto closing = phraseOf("cmu_14_01", 3.f, 5.f, 2.f);
    auto pelvis = BodyPoint {.joint = BodyJoint::Pelvis};
    closing.mark = performance
                       .landingOf(closing,
                                  closing.to,
                                  pelvis,
                                  performance.placeAt(0.f, pelvis),
                                  opening.mark->heading)
                       .mark;
    performance.add(closing);
    performance.loopOver(length);
    check(near(performance.getEnd(), length));

    for (const auto& problem: performance.findProblems())
        check(problem.phrase == 1 && problem.fault == PhraseFault::Sliding);

    checkSameFooting(performance.at(0.f).footing, *opening.mark, 1e-3f);
    checkSameFooting(performance.at(length).footing, *opening.mark, 1e-3f);
    checkSameBody(performance.at(0.f).body, performedTake("cmu_14_01").at(5.f).body);
    checkSameBody(performance.at(0.f).body, performance.at(length).body);

    auto uncut = Performance {performerFit()};
    closing.to = opening.to;
    uncut.add(closing);

    for (auto time = length - 0.2f; time < length + 0.5f; time += frame)
    {
        auto wanted = whereAllIs(uncut, time);
        auto looped = whereAllIs(performance, time);

        for (int i = 0; i < wanted.size(); ++i)
            check(near(looped[i], wanted[i], 1e-3f));
    }

    checkMovesWithoutJumps(performance, length - 0.2f, length + 0.4f);
};

auto tPerformanceLoopsOpen = test("Performance/fadesAcrossAnOpenSeam") = []
{
    auto performance = Performance {performerFit()};
    auto opening = phraseOf("cmu_14_01", 2.f, 3.f, 0.f);
    opening.mark = Footing {.heading = 7.f};
    performance.add(opening);
    performance.add(phraseOf("cmu_07_01", 0.5f, 1.5f, 1.f));
    performance.loopOver(2.f);

    check(countFaults(performance, PhraseFault::Sliding) == 1);
    checkMovesWithoutJumps(performance, 1.8f, 2.4f);
    check(performance.leadAt(2.05f).phrase == 1);
    check(performance.leadAt(0.05f).phrase == 1);
    check(near(performance.leadAt(0.05f).takeTime, 1.55f, 1e-3f));
    check(performance.leadAt(0.2f).phrase == 0);
    check(near(performance.leadOf(1).start, 1.125f));
    check(near(performance.leadOf(1).end, 2.125f));
};

auto tPerformedStrikes = test("Performance/timesAndPlacesItsStrikes") = []
{
    constexpr auto scale = 1.1f;

    const auto& punches = performedAnalysis("cmu_17_10");
    const auto& kicks = performedAnalysis("cmu_135_04");
    const auto& punch = firstStrike(punches, true);
    const auto& kick = firstStrike(kicks, false);

    auto performance = Performance {lankyFit(), scale};
    auto first =
        phraseOf("cmu_17_10", punch.contact - 0.8f, punch.contact + 0.4f, 0.f);
    first.analysis = &punches;
    first.mark = Footing {.position = {2.f, 0.f, 1.f}, .heading = 2.f};
    performance.add(first);

    auto second = phraseOf(
        "cmu_135_04", kick.contact - 0.9f, kick.contact + 0.5f, first.getEnd());
    second.analysis = &kicks;
    second.side = TakeSide::Mirrored;
    second.pace = 1.25f;
    performance.add(second);

    auto performed = analysePerformance(performance);
    auto hasPunch = false;
    auto hasKick = false;

    for (const auto& [phrase, strike, place]: performed.strikes)
    {
        hasPunch |= phrase == 0 && near(strike.contact, 0.8f, 1e-3f)
                    && strike.limb == punch.limb;
        hasKick |= phrase == 1 && near(strike.contact, 1.2f + 0.72f, 1e-3f)
                   && strike.limb == mirrored(kick.limb)
                   && near(strike.speed, kick.speed * 1.25f, 1e-3f);

        check(strike.start <= strike.contact && strike.contact <= strike.end);
        check(performance.leadAt(strike.contact).phrase == phrase);

        auto moment = performance.at(strike.contact);
        auto pose = restPose(lankyModel());
        lankyFit().write(pose, moment.body, {});
        auto end = PoseShaper {lankyModel(), pose}.positionOf(
            lankyFit().nodeOf(endJointOf(strike.limb)));
        check(near(place, moment.footing.toWorld(end * scale), 1e-3f));
    }

    check(hasPunch);
    check(hasKick);
    check(!performed.planted.empty());

    for (const auto& plant: performed.planted)
    {
        check(plant.time.start >= 0.f && plant.time.getLength() > 0.f);
        check(plant.time.end <= performance.getEnd() + 1e-3f);
        auto ball = lankyFit().ballOf(plant.foot);
        auto middle = 0.5f * (plant.time.start + plant.time.end);
        check(near(plant.place, performance.placeAt(middle, ball), 0.2f));
    }
};

auto tPerformedAcrossSeam = test("Performance/splitsWhatStandsAcrossTheSeam") = []
{
    const auto& analysis = performedAnalysis("cmu_77_03");
    auto performance = Performance {performerFit()};

    for (auto start: {0.f, 1.f})
    {
        auto phrase = phraseOf("cmu_77_03", 1.f, 2.f, start);
        phrase.analysis = &analysis;
        performance.add(phrase);
    }

    performance.loopOver(2.f);

    for (const auto& plant: analysePerformance(performance).planted)
    {
        check(plant.time.start >= 0.f);
        check(plant.time.end <= 2.f);
        check(plant.time.getLength() >= 0.f);
    }
};

auto tFittedPlaces = test("Performance/placesTheBodyAsItIsWritten") = []
{
    const auto& model = lankyModel();
    const auto& fit = lankyFit();

    for (auto time: {1.f, 5.1f, 7.7f})
    {
        auto body = performedTake("cmu_135_04").at(time).body;
        auto places = fit.placesOf(body);
        auto pose = restPose(model);
        fit.write(pose, body, {});
        auto shaper = PoseShaper {model, pose};

        for (auto joint: bodyJoints())
            check(near(places.of(joint),
                       shaper.positionOf(findNode(model, nodeNameOf(joint))),
                       1e-3f));

        auto knuckle = findNode(model, "middle_01_l");
        auto along = length(model.nodes[knuckle].local.translation);
        check(near(fit.placeOf(body, fit.knucklesOf(BodyLimb::LeftHand, along)),
                   shaper.positionOf(knuckle),
                   1e-3f));
        check(near(fit.placeOf(body, fit.ballOf(BodyLimb::RightFoot)),
                   places.of(BodyJoint::RightBall)));
    }

    auto heel = fit.placeOf(
        {.pelvis = makeBodyRig(performedLibrary()).positionOf(BodyJoint::Pelvis)},
        fit.heelOf(BodyLimb::LeftFoot));
    auto ankle = makeBodyRig(model).positionOf(BodyJoint::LeftFoot);
    check(near(heel.y, 0.f, 0.01f));
    check(heel.z < ankle.z);
};

auto tStrikeLands = test("Performance/standsWhereAStrikeLands") = []
{
    constexpr auto scale = 1.05f;

    for (auto byHand: {true, false})
    {
        auto name = std::string {byHand ? "cmu_17_10" : "cmu_135_04"};
        const auto& strike = firstStrike(performedAnalysis(name), byHand);
        auto point = byHand ? lankyFit().knucklesOf(strike.limb)
                            : lankyFit().ballOf(strike.limb);

        for (auto direction = 0.f; direction < 6.f; direction += 1.3f)
        {
            auto performance = Performance {lankyFit(), scale};
            auto approach = phraseOf("cmu_77_03", 1.f, 2.f, 0.f);
            approach.mark = Footing {.position = {-1.f, 0.f, 3.f}, .heading = 1.f};
            performance.add(approach);

            auto coming = performance.at(1.f).footing.position;
            auto target =
                coming + Footing {.heading = direction}.toWorld({0.f, 1.3f, 2.f});
            auto phrase =
                phraseOf(name, strike.contact - 0.7f, strike.contact + 0.3f, 1.f);
            auto landing =
                performance.landingOf(phrase, strike.contact, point, target);
            phrase.mark = landing.mark;

            auto turned = landing.footing.heading + 0.8f;
            auto askew = phrase;
            askew.mark =
                performance.landingOf(phrase, strike.contact, point, target, turned)
                    .mark;
            auto kept = performance;
            kept.add(askew);
            performance.add(phrase);

            auto contact = phrase.timeOf(strike.contact);
            auto hit = performance.placeAt(contact, point);
            check(near({hit.x, 0.f, hit.z}, {target.x, 0.f, target.z}, 1e-3f));
            check(near(hit.y + landing.targetAbove, target.y, 1e-3f));
            checkSameFooting(
                performance.at(contact).footing, landing.footing, 1e-3f);

            auto toComer = normalize(coming - Vec3 {target.x, 0.f, target.z});
            auto toFeet = landing.footing.position - Vec3 {target.x, 0.f, target.z};
            check(dot(normalize(toFeet), toComer) > 0.999f);

            auto keptHit = kept.placeAt(contact, point);
            check(
                near({keptHit.x, 0.f, keptHit.z}, {target.x, 0.f, target.z}, 1e-3f));
            check(near(aheadOf(kept.at(contact).footing),
                       aheadOf({.heading = turned}),
                       1e-3f));
        }
    }
};

auto tReceiverStands = test("Performance/bringsAChestToATarget") = []
{
    auto chest =
        BodyPoint {.joint = BodyJoint::UpperSpine, .offset = {0.f, 0.05f, 0.12f}};
    auto target = Vec3 {4.f, 1.3f, -2.f};
    auto performance = Performance {lankyFit()};
    auto phrase = phraseOf("cmu_14_01", 2.f, 4.f, 0.f);
    auto landing = performance.landingOf(phrase, 3.f, chest, target, 2.2f);
    phrase.mark = landing.mark;
    performance.add(phrase);

    auto place = performance.placeAt(1.f, chest);
    check(near({place.x, 0.f, place.z}, {target.x, 0.f, target.z}, 1e-3f));
    check(near(place.y + landing.targetAbove, target.y, 1e-3f));
    check(near(performance.at(1.f).footing.heading, 2.2f, 1e-3f));
};

auto tPerformanceEmpty = test("Performance/standsAtTheOriginWhenEmpty") = []
{
    auto performance = Performance {performerFit()};
    checkSameFooting(performance.at(1.f).footing, {});
    check(performance.leadAt(1.f).phrase == -1);
    check(performance.getEnd() == 0.f);
    check(performance.findProblems().empty());
    performance.loopOver(3.f);
    checkSameFooting(performance.at(4.f).footing, {});
};
