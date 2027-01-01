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
constexpr auto stagedFrame = 1.f / 60.f;
constexpr auto stagedScale = 1.05f;
constexpr auto stagedFeet =
    Array<BodyLimb, 2> {BodyLimb::LeftFoot, BodyLimb::RightFoot};

const Model& stagedLibrary()
{
    static const auto model = importGltf(ownAsset("OverclockMoves.glb")).model;
    check(model.has_value());
    return *model;
}

struct StagedTake
{
    MotionTake take;
    TakeAnalysis analysis;
};

const StagedTake& stagedTake(const std::string& name)
{
    static auto known = std::map<std::string, StagedTake> {};
    auto found = known.find(name);

    if (found == known.end())
    {
        auto index = findAnimation(stagedLibrary(), name);
        check(index >= 0);
        auto take = MotionTake {stagedLibrary(), index};
        auto analysis = analyseTake(take);
        found = known.emplace(name, StagedTake {take, analysis}).first;
    }

    return found->second;
}

const BodyFit& stagedFit()
{
    static const auto fit = BodyFit {stagedLibrary(), stagedLibrary()};
    return fit;
}

TakePhrase stagedPhrase(const std::string& name, float from, float to, float start)
{
    const auto& [take, analysis] = stagedTake(name);
    return {.take = &take,
            .analysis = &analysis,
            .from = from,
            .to = to,
            .start = start};
}

Performance performedOnce(const std::string& name, float from, float to)
{
    auto performance = Performance {stagedFit(), stagedScale};
    auto phrase = stagedPhrase(name, from, to, 0.f);
    phrase.mark = Footing {.position = {1.f, 0.f, -2.f}, .heading = 2.5f};
    performance.add(phrase);
    return performance;
}

// The second phrase stands that far from where the first one ends.
Performance performedApart(const Vec3& apart)
{
    auto performance = Performance {stagedFit(), stagedScale};
    performance.add(stagedPhrase("cmu_14_01", 2.f, 4.f, 0.f));
    auto second = stagedPhrase("cmu_14_01", 4.f, 6.f, 2.f);
    second.mark = performance.at(2.f).footing;
    second.mark->position += apart;
    performance.add(second);
    return performance;
}

// Stands on both feet, as nearly still as a take has it.
Performance standingApart(const Vec3& apart)
{
    auto performance = Performance {stagedFit(), stagedScale};
    performance.add(stagedPhrase("cmu_135_04", 0.f, 0.5f, 0.f));
    auto second = stagedPhrase("cmu_135_04", 0.f, 0.5f, 0.5f);
    second.mark = performance.at(0.5f).footing;
    second.mark->position += apart;
    performance.add(second);
    return performance;
}

Vec3 stagedPlace(const Performance& performance,
                 const BodyMoment& moment,
                 const BodyPoint& point)
{
    return moment.footing.toWorld(performance.getFit().placeOf(moment.body, point)
                                  * performance.getCharacterScale());
}

BodyPlaces stagedPlaces(const BodyMoment& moment)
{
    auto places = stagedFit().placesOf(moment.body);

    for (auto& place: places.places)
        place = moment.footing.toWorld(place * stagedScale);

    return places;
}

float levelDistance(const Vec3& a, const Vec3& b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

// How far a knee or an elbow is bent, negative if backwards.
float bendOf(const BodyPose& body, BodyLimb limb)
{
    auto places = stagedFit().placesOf(body);
    auto lower = *parentOf(endJointOf(limb));
    auto upper = *parentOf(lower);
    auto above = normalize(places.of(lower) - places.of(upper));
    auto below = normalize(places.of(endJointOf(limb)) - places.of(lower));
    auto axis = cross(above, below);
    auto angle = std::atan2(length(axis), dot(above, below));
    return dot(axis, stagedFit().hingeOf(body, limb)) < 0.f ? -angle : angle;
}

struct HeldMeasure
{
    // Of a ball from where it was at the start of a hold.
    float driftBefore = 0.f;
    float driftAfter = 0.f;
    float offGround = 0.f;
    float underGround = 0.f;
    float pelvisShift = 0.f;
    float leastBend = 10.f;
    // Over what the frames before and after move by.
    float jumpBefore = 0.f;
    float jumpAfter = 0.f;
};

float worstJumpIn(const Vector<BodyPlaces>& samples)
{
    constexpr auto growth = 2.f;
    auto worst = 0.f;

    for (int i = 1; i + 2 < samples.size(); ++i)
    {
        for (auto joint: bodyJoints())
        {
            auto moved = [&](int at)
            { return length(samples[at + 1].of(joint) - samples[at].of(joint)); };
            worst = std::max(
                worst, moved(i) - growth * std::max(moved(i - 1), moved(i + 1)));
        }
    }

    return worst;
}

int holdAtTime(const Vector<FootHold>& holds, float time)
{
    for (int i = 0; i < holds.size(); ++i)
    {
        if (holds[i].time.contains(time))
            return i;
    }

    return -1;
}

HeldMeasure measureHeld(const HeldFeet& held)
{
    const auto& performance = held.getPerformance();
    const auto& fit = performance.getFit();
    auto result = HeldMeasure {};
    auto before = Vector<BodyPlaces> {};
    auto after = Vector<BodyPlaces> {};
    auto lastHold = Array<int, 2> {-1, -1};
    auto firstBefore = Array<Vec3, 2> {};
    auto firstAfter = Array<Vec3, 2> {};

    for (auto time = 0.f; time < performance.getEnd(); time += stagedFrame)
    {
        auto was = performance.at(time);
        auto now = held.at(time);
        result.pelvisShift = std::max(result.pelvisShift, length(now.pelvisShift));
        before.add(stagedPlaces(was));
        after.add(stagedPlaces(now.moment));

        for (int i = 0; i < 2; ++i)
        {
            auto foot = stagedFeet[i];
            auto ball = fit.ballOf(foot);
            auto place = stagedPlace(performance, now.moment, ball);
            auto heel = stagedPlace(performance, now.moment, fit.heelOf(foot));
            auto resting = fit.restingPlaceOf(ball).y * stagedScale;
            auto over = place.y - resting - held.groundAt(place);
            result.underGround =
                std::max({result.underGround, -over, held.groundAt(heel) - heel.y});
            result.leastBend =
                std::min(result.leastBend, bendOf(now.moment.body, foot));

            auto hold = holdAtTime(held.holdsOf(foot), time);

            if (hold < 0)
                continue;

            auto wasPlace = stagedPlace(performance, was, ball);

            if (hold != lastHold[i])
            {
                lastHold[i] = hold;
                firstBefore[i] = wasPlace;
                firstAfter[i] = place;
            }

            result.driftBefore =
                std::max(result.driftBefore, length(wasPlace - firstBefore[i]));
            result.driftAfter =
                std::max(result.driftAfter, length(place - firstAfter[i]));
            result.offGround = std::max(result.offGround, std::abs(over));
        }
    }

    result.jumpBefore = worstJumpIn(before);
    result.jumpAfter = worstJumpIn(after);
    return result;
}

struct NamedPerformance
{
    std::string name;
    Performance performance;
};

Vector<NamedPerformance> performancesToHold()
{
    auto all = Vector<NamedPerformance> {};
    all.add({"walk", performedOnce("cmu_07_01", 0.2f, 2.5f)});
    all.add({"stepping punches", performedOnce("cmu_135_09", 2.f, 7.f)});
    all.add({"boxing", performedOnce("cmu_17_10", 2.f, 6.f)});
    all.add({"kick", performedOnce("cmu_135_04", 1.f, 5.f)});
    all.add({"steps back", performedOnce("cmu_76_11", 0.5f, 3.f)});
    all.add({"15 cm apart", performedApart({0.12f, 0.f, 0.09f})});
    all.add({"all the boxing", performedOnce("cmu_14_01", 0.f, 46.f)});
    all.add({"all the kicks", performedOnce("cmu_135_04", 0.f, 10.8f)});
    all.add({"all the steps", performedOnce("cmu_135_09", 0.f, 17.8f)});
    return all;
}

struct StagedStrike
{
    Performance performance;
    StrikeAim aim;
};

// A punch or a kick of a take, aimed at where it hits anyway.
StagedStrike stagedStrike(const std::string& name, BodyLimb limb, float contact)
{
    auto performance = performedOnce(name, contact - 0.8f, contact + 0.8f);
    auto analysis = analysePerformance(performance);
    auto found =
        std::find_if(analysis.strikes.begin(),
                     analysis.strikes.end(),
                     [&](const PerformedStrike& performed)
                     {
                         return performed.strike.limb == limb
                                && near(performed.strike.contact, 0.8f, 0.05f);
                     });
    check(found != analysis.strikes.end());

    auto held = HeldFeet {performance, analysis};
    auto point =
        isHand(limb) ? stagedFit().knucklesOf(limb) : stagedFit().ballOf(limb);
    return {.performance = performance,
            .aim = {.strike = found->strike,
                    .point = point,
                    .target = stagedPlace(
                        performance, held.at(found->strike.contact).moment, point)}};
}

Vector<StagedStrike> strikesToAim()
{
    return {stagedStrike("cmu_17_10", BodyLimb::RightHand, 18.05f),
            stagedStrike("cmu_14_01", BodyLimb::LeftHand, 2.4f),
            stagedStrike("cmu_135_04", BodyLimb::RightFoot, 3.12f)};
}

// Between the way the face points and the way to the target.
float angleOffTarget(const BodyPose& body, const Vec3& target)
{
    auto eyes = stagedFit().placeOf(body, eyesPoint());
    auto face = body.turnOf(BodyJoint::Head) * Vec3 {0.f, 0.f, 1.f};
    return std::acos(std::clamp(dot(face, normalize(target - eyes)), -1.f, 1.f));
}

Vec3 faceFromChest(const BodyPose& body)
{
    return body.turnOf(BodyJoint::UpperSpine).inverse()
           * (body.turnOf(BodyJoint::Head) * Vec3 {0.f, 0.f, 1.f});
}
} // namespace

auto tLimbReaches = test("Staging/reachesWithALimb") = []
{
    const auto& fit = stagedFit();

    for (auto name: {"cmu_14_01", "cmu_135_04"})
    {
        for (auto time: {1.f, 2.4f, 3.1f, 4.8f})
        {
            auto body = stagedTake(name).take.at(time).body;

            for (auto limb: bodyLimbs())
            {
                auto points = Vector<BodyPoint> {{.joint = endJointOf(limb)}};
                points.add(isHand(limb) ? fit.knucklesOf(limb) : fit.ballOf(limb));

                if (!isHand(limb))
                    points.add(fit.heelOf(limb));

                for (const auto& point: points)
                {
                    for (auto offset: {Vec3 {0.06f, 0.f, 0.f},
                                       Vec3 {0.f, 0.08f, 0.f},
                                       Vec3 {-0.03f, -0.02f, -0.1f},
                                       Vec3 {0.f, 0.f, 0.f}})
                    {
                        for (auto follows: {false, true})
                        {
                            auto place = fit.placeOf(body, point) + offset;
                            auto reach = reachedWith(fit,
                                                     body,
                                                     {.limb = limb,
                                                      .point = point,
                                                      .place = place,
                                                      .endFollows = follows});
                            auto reached = fit.placeOf(reach.body, point);
                            check(
                                near(length(reached - place), reach.shortBy, 1e-3f));
                            check(bendOf(reach.body, limb) > 0.1f);

                            if (reach.shortBy > 1e-3f)
                                check(bendOf(reach.body, limb) < 0.2f);

                            auto end = endJointOf(limb);
                            auto keepsTurn = std::abs(dot(reach.body.turnOf(end),
                                                          body.turnOf(end)))
                                             > 0.99999f;
                            check(follows || keepsTurn);
                        }
                    }
                }
            }
        }
    }
};

auto tLowerBoneReaches = test("Staging/reachesWithAForearmOrAShin") = []
{
    const auto& fit = stagedFit();

    for (auto time: {1.f, 2.4f, 3.1f, 4.8f})
    {
        auto body = stagedTake("cmu_14_01").take.at(time).body;

        for (auto limb: bodyLimbs())
        {
            auto end = BodyPoint {.joint = endJointOf(limb)};
            check(near(fit.placeOf(body, fit.alongLowerBoneOf(limb, 1.f)),
                       fit.placeOf(body, end),
                       1e-3f));

            for (auto share: {0.6f, 0.9f})
            {
                auto point = fit.alongLowerBoneOf(limb, share);
                auto place = fit.placeOf(body, point) + Vec3 {0.05f, 0.04f, -0.05f};
                auto reach = reachedWith(
                    fit, body, {.limb = limb, .point = point, .place = place});
                auto reached = fit.placeOf(reach.body, point);
                auto lower = point.joint;
                auto bent = reach.body.turnOf(lower) * body.turnOf(lower).inverse();
                auto followed = bent * body.turnOf(end.joint);
                check(near(length(reached - place), reach.shortBy, 1e-3f));
                check(reach.shortBy < 0.05f);
                check(std::abs(dot(reach.body.turnOf(end.joint), followed))
                      > 0.9999f);
            }
        }
    }
};

auto tLimbFallsShort = test("Staging/stopsShortOfStraight") = []
{
    const auto& fit = stagedFit();
    auto body = stagedTake("cmu_14_01").take.at(1.f).body;

    for (auto limb: bodyLimbs())
    {
        auto point = BodyPoint {.joint = endJointOf(limb)};
        auto place = fit.placeOf(body, point) + Vec3 {0.2f, -0.1f, 1.5f};
        auto target = LimbTarget {.limb = limb, .point = point, .place = place};
        auto reach = reachedWith(fit, body, target);
        auto left = length(fit.placeOf(reach.body, point) - place);
        check(reach.shortBy > 0.3f);
        check(near(reach.shortBy, left, 1e-4f));
        check(bendOf(reach.body, limb) > 0.05f);
        check(bendOf(reach.body, limb) < 0.2f);
    }
};

auto tLimbWeight = test("Staging/reachesByWeight") = []
{
    const auto& fit = stagedFit();
    auto body = stagedTake("cmu_14_01").take.at(1.f).body;

    for (auto limb: bodyLimbs())
    {
        auto point = BodyPoint {.joint = endJointOf(limb)};
        auto start = fit.placeOf(body, point);
        auto target = LimbTarget {.limb = limb,
                                  .point = point,
                                  .place = start + Vec3 {0.02f, 0.08f, -0.05f},
                                  .weight = 0.f};
        auto none = reachedWith(fit, body, target);

        for (auto joint: bodyJoints())
            check(none.body.turnOf(joint) == body.turnOf(joint));

        target.weight = 0.5f;
        auto half = fit.placeOf(reachedWith(fit, body, target).body, point);
        check(near(half, lerp(start, target.place, 0.5f), 1e-3f));
    }
};

auto tFeetHold = test("Staging/holdsPlantedFeetStill") = []
{
    for (const auto& [name, performance]: performancesToHold())
    {
        auto held = HeldFeet {performance, analysePerformance(performance)};
        auto measured = measureHeld(held);

        check(measured.driftBefore > 0.02f);
        check(measured.driftAfter < 0.001f);
        check(measured.offGround < 0.002f);
        check(measured.underGround < 0.001f);
        check(measured.pelvisShift < 0.08f);
        check(measured.leastBend > 0.1f);
        check(measured.jumpAfter < measured.jumpBefore + 0.004f);
    }
};

auto tPlantsAreHeld = test("Staging/holdsWhatTheAnalysisHasPlanted") = []
{
    for (const auto& [name, performance]: performancesToHold())
    {
        auto analysis = analysePerformance(performance);
        auto held = HeldFeet {performance, analysis};

        for (const auto& plant: analysis.planted)
        {
            const auto& holds = held.holdsOf(plant.foot);
            auto isShort = plant.time.getLength() < 0.25f;

            for (auto time = plant.time.start; time <= plant.time.end;
                 time += stagedFrame)
            {
                auto isStepping = std::any_of(
                    holds.begin(),
                    holds.end(),
                    [&](const FootHold& hold)
                    {
                        return hold.isSteppedTo
                               && std::abs(hold.time.start - time) < 0.4f;
                    });
                check(isShort || isStepping || holdAtTime(holds, time) >= 0
                      || holdAtTime(holds, time + 1e-3f) >= 0
                      || holdAtTime(holds, time - 1e-3f) >= 0);
            }
        }
    }
};

auto tStepsBetweenHolds = test("Staging/stepsFromOneHoldToTheNext") = []
{
    auto performance = standingApart({0.12f, 0.f, 0.09f});
    auto held = HeldFeet {performance, analysePerformance(performance)};
    auto stepped = Array<TimeSpan, 2> {};

    for (int i = 0; i < 2; ++i)
    {
        const auto& holds = held.holdsOf(stagedFeet[i]);
        auto ball = stagedFit().ballOf(stagedFeet[i]);
        check(holds.size() == 2);
        check(holds[1].isSteppedTo);
        check(near(levelDistance(holds[0].place, holds[1].place), 0.15f, 0.03f));

        stepped[i] = {.start = holds[0].time.end, .end = holds[1].time.start};
        check(stepped[i].getLength() > 0.15f);
        check(stepped[i].getLength() < 0.25f);

        auto placeAt = [&](float time)
        { return stagedPlace(performance, held.at(time).moment, ball); };
        auto middle = 0.5f * (stepped[i].start + stepped[i].end);
        check(near(placeAt(stepped[i].start), holds[0].place, 1e-3f));
        check(near(placeAt(stepped[i].end), holds[1].place, 1e-3f));
        check(placeAt(middle).y > holds[0].place.y + 0.03f);
        check(placeAt(middle).y < holds[0].place.y + 0.06f);
    }

    auto isFirst = stepped[0].start < stepped[1].start;
    check(near(stepped[isFirst ? 0 : 1].end, stepped[isFirst ? 1 : 0].start, 1e-3f));
};

auto tStaysPut = test("Staging/staysWhereTheNextHoldIsNear") = []
{
    auto performance = standingApart({0.01f, 0.f, 0.f});
    auto held = HeldFeet {performance, analysePerformance(performance)};

    for (auto foot: stagedFeet)
    {
        const auto& holds = held.holdsOf(foot);
        check(holds.size() == 2);
        check(!holds[1].isSteppedTo);
        check(holds[0].place == holds[1].place);
    }

    check(measureHeld(held).driftAfter < 0.001f);
};

auto tHeldLoop = test("Staging/holdsAcrossTheSeamOfALoop") = []
{
    constexpr auto length = 4.f;

    auto performance = performedApart({0.f, 0.f, 0.f});
    performance.loopOver(length);
    auto held = HeldFeet {performance, analysePerformance(performance)};
    auto samples = Vector<BodyPlaces> {};

    for (auto time = length - 0.6f; time < length + 0.6f; time += stagedFrame)
    {
        auto moment = held.at(time).moment;
        samples.add(stagedPlaces(moment));
        auto again = stagedPlaces(held.at(time - length).moment);

        for (auto joint: bodyJoints())
            check(near(samples.back().of(joint), again.of(joint), 2e-3f));
    }

    check(worstJumpIn(samples) < 0.02f);
};

auto tFeetOnSlope = test("Staging/standsOnASlope") = []
{
    auto slope = [](const Vec3& place)
    { return 0.3f + 0.08f * place.x - 0.05f * place.z; };

    for (auto name: {"cmu_07_01", "cmu_135_04"})
    {
        auto performance = performedOnce(name, 0.2f, 2.5f);
        auto held = HeldFeet {performance, analysePerformance(performance), slope};
        auto measured = measureHeld(held);
        check(measured.driftAfter < 0.001f);
        check(measured.offGround < 0.002f);
        check(measured.underGround < 0.002f);
        check(measured.pelvisShift < 0.08f);
        check(measured.jumpAfter < measured.jumpBefore + 0.01f);
    }
};

auto tFeetOnKerb = test("Staging/stepsUpAKerb") = []
{
    auto performance = performedOnce("cmu_07_01", 0.2f, 2.5f);
    auto analysis = analysePerformance(performance);
    auto start = performance.at(0.f).footing.position;
    auto way = performance.at(performance.getEnd()).footing.position - start;
    auto kerb = [=](const Vec3& place)
    { return dot(place - start, way) > 0.5f * dot(way, way) ? 0.12f : 0.f; };
    auto held = HeldFeet {performance, analysis, kerb};
    auto measured = measureHeld(held);
    check(measured.jumpAfter < 0.05f);
    check(measured.driftAfter < 0.001f);
    check(measured.offGround < 0.002f);
    check(measured.underGround < 0.002f);
    check(measured.leastBend > 0.1f);

    auto pelvisOver = [&](float time)
    {
        return stagedPlaces(held.at(time).moment).of(BodyJoint::Pelvis).y
               - stagedPlaces(performance.at(time)).of(BodyJoint::Pelvis).y;
    };
    check(std::abs(pelvisOver(0.f)) < 0.05f);
    check(near(pelvisOver(performance.getEnd()), 0.12f, 0.05f));
};

auto tStrikesLand = test("Staging/landsAStrikeOnItsTarget") = []
{
    for (const auto& [performance, natural]: strikesToAim())
    {
        auto held = HeldFeet {performance, analysePerformance(performance)};
        const auto& strike = natural.strike;

        for (auto offset: {Vec3 {0.06f, 0.f, 0.f},
                           Vec3 {-0.06f, 0.f, 0.f},
                           Vec3 {0.f, 0.06f, 0.f},
                           Vec3 {0.f, -0.06f, 0.f},
                           Vec3 {0.f, 0.f, 0.06f},
                           Vec3 {0.f, 0.f, -0.06f}})
        {
            auto aim = natural;
            aim.target += offset;
            auto aimedThen = [&](float time)
            { return aimedAt(held, held.at(time).moment, time, aim); };

            auto hit = aimedThen(strike.contact);
            auto hitAt = stagedPlace(performance, hit.moment, aim.point);
            check(near(hit.weight, 1.f));
            check(!hit.isCapped);
            check(near(hitAt, aim.target, 2e-3f));

            for (auto time: {strike.start, strike.end})
                check(
                    near(stagedPlace(performance, aimedThen(time).moment, aim.point),
                         stagedPlace(performance, held.at(time).moment, aim.point),
                         1e-4f));

            auto samples = Vector<BodyPlaces> {};
            auto before = Vector<BodyPlaces> {};

            for (auto time = 0.f; time < performance.getEnd(); time += stagedFrame)
            {
                auto aimed = aimedThen(time);
                samples.add(stagedPlaces(aimed.moment));
                before.add(stagedPlaces(held.at(time).moment));
                check(bendOf(aimed.moment.body, strike.limb) > 0.1f);

                for (auto foot: stagedFeet)
                {
                    auto ball = stagedFit().ballOf(foot);

                    if (foot != strike.limb)
                        check(near(samples.back().of(ball.joint),
                                   before.back().of(ball.joint),
                                   1e-3f));
                }
            }

            check(worstJumpIn(samples) < worstJumpIn(before) + 0.02f);
        }
    }
};

auto tStrikeCapped = test("Staging/givesUpOnATargetFarAway") = []
{
    for (const auto& [performance, natural]: strikesToAim())
    {
        auto held = HeldFeet {performance, analysePerformance(performance)};
        auto contact = natural.strike.contact;
        auto aim = natural;
        aim.target += Vec3 {0.f, 1.f, 0.f};
        aim.furthest = 0.1f;
        auto hit = aimedAt(held, held.at(contact).moment, contact, aim);
        auto moved =
            stagedPlace(performance, hit.moment, aim.point) - natural.target;
        check(hit.isCapped);
        check(length(moved) < 0.101f);
        check(moved.y > 0.05f);
    }
};

auto tGazePoints = test("Staging/looksAtATarget") = []
{
    const auto& fit = stagedFit();

    for (auto time: {1.f, 2.4f, 5.f, 8.f})
    {
        auto body = stagedTake("cmu_14_01").take.at(time).body;
        auto eyes = fit.placeOf(body, eyesPoint());
        const auto& chest = body.turnOf(BodyJoint::UpperSpine);

        for (auto way: {Vec3 {0.f, 0.f, 2.f},
                        Vec3 {1.5f, 0.2f, 1.5f},
                        Vec3 {-1.5f, -0.4f, 1.5f}})
        {
            auto gaze = Gaze {.target = eyes + chest * way};
            auto was = angleOffTarget(body, gaze.target);
            auto last = was;

            for (auto weight: {0.25f, 0.5f, 0.75f, 1.f})
            {
                gaze.weight = weight;
                auto looking = lookingAt(fit, body, gaze);
                auto now = angleOffTarget(looking, gaze.target);
                check(now < std::max(last + 0.01f, 0.1f));
                last = now;

                for (auto hand: {BodyLimb::LeftHand, BodyLimb::RightHand})
                    check(near(fit.placesOf(looking).of(endJointOf(hand)),
                               fit.placesOf(body).of(endJointOf(hand)),
                               2e-3f));
            }

            check(last < 0.1f);
        }

        auto unmoved = lookingAt(
            fit,
            body,
            {.target = eyes + chest * Vec3 {2.f, 0.f, 0.f}, .weight = 0.f});
        check(angleOffTarget(unmoved, eyes) == angleOffTarget(body, eyes));
    }
};

auto tGazeLimits = test("Staging/looksNoFurtherThanANeckTurns") = []
{
    const auto& fit = stagedFit();
    auto limits = GazeLimits {};
    auto body = stagedTake("cmu_14_01").take.at(2.4f).body;
    auto eyes = fit.placeOf(body, eyesPoint());
    const auto& chest = body.turnOf(BodyJoint::UpperSpine);
    auto last = Vec3 {};

    for (int i = 0; i <= 360; ++i)
    {
        auto angle = static_cast<float>(i) * 0.0174533f;

        for (auto height: {-3.f, 0.f, 3.f})
        {
            auto way = Vec3 {2.f * std::sin(angle), height, 2.f * std::cos(angle)};
            auto looking = lookingAt(
                fit, body, {.target = eyes + chest * way, .limits = limits});
            auto face = faceFromChest(looking);
            check(std::abs(std::atan2(face.x, face.z)) < limits.sideways + 0.02f);
            check(std::asin(face.y) < limits.up + 0.02f);
            check(std::asin(face.y) > -limits.down - 0.02f);

            if (height == 0.f && i > 0)
                check(length(face - last) < 0.08f);

            if (height == 0.f)
                last = face;
        }
    }
};

auto tStaged = test("Staging/correctsAWholeMoment") = []
{
    for (auto [performance, aim]: strikesToAim())
    {
        auto held = HeldFeet {performance, analysePerformance(performance)};
        aim.target += Vec3 {0.03f, 0.04f, 0.02f};
        auto contact = aim.strike.contact;
        auto footing = held.at(contact).moment.footing;
        auto gaze = Gaze {.target = footing.toWorld({0.3f, 1.6f, 1.8f})};

        auto staged = stagedAt(held, contact, {aim}, gaze);
        check(staged.aimed.size() == 1);
        check(near(
            stagedPlace(performance, staged.moment, aim.point), aim.target, 2e-3f));
        check(angleOffTarget(staged.moment.body,
                             footing.toLocal(gaze.target) * (1.f / stagedScale))
              < 0.2f);

        auto standing =
            isHand(aim.strike.limb) ? BodyLimb::LeftFoot : mirrored(aim.strike.limb);
        auto ball = stagedFit().ballOf(standing);
        check(near(stagedPlace(performance, staged.moment, ball),
                   stagedPlace(performance, held.at(contact).moment, ball),
                   1e-3f));
    }
};
