#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <map>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
const Model& takeLibrary()
{
    static const auto model = importGltf(ownAsset("OverclockMoves.glb")).model;
    check(model.has_value());
    return *model;
}

MotionTake libraryTake(std::string_view name)
{
    auto index = findAnimation(takeLibrary(), name);
    check(index >= 0);
    return {takeLibrary(), index};
}

const TakeAnalysis& analysisOf(const std::string& name)
{
    static auto known = std::map<std::string, TakeAnalysis> {};

    if (!known.contains(name))
        known[name] = analyseTake(libraryTake(name));

    return known[name];
}

int countHands(const TakeAnalysis& analysis)
{
    auto count = 0;

    for (const auto& strike: analysis.strikes)
        count += strike.kind == StrikeKind::Strike && isHand(strike.limb) ? 1 : 0;

    return count;
}

float secondsStanding(const TakeAnalysis& analysis, BodyLimb foot)
{
    auto seconds = 0.f;

    for (const auto& plant: analysis.planted)
        seconds += plant.foot == foot ? plant.time.getLength() : 0.f;

    return seconds;
}

void checkInOrder(const TakeAnalysis& analysis)
{
    for (const auto& strike: analysis.strikes)
    {
        check(strike.start < strike.peak);
        check(strike.peak < strike.contact);
        check(strike.contact <= strike.end);
        check(strike.start >= 0.f);
        check(strike.end <= analysis.duration + 1e-3f);
        check(near(length(strike.direction), 1.f, 1e-3f));
    }
}

Quat turnBetween(const Vec3& from, const Vec3& to)
{
    auto axis = cross(from, to);
    return Quat::fromAxisAngle(normalize(axis),
                               std::atan2(length(axis), dot(from, to)));
}

struct ArmKey
{
    float time;
    Vec3 upper;
    Vec3 lower;
};

constexpr auto hangingArm = Vec3 {0.02f, -1.f, 0.05f};
constexpr auto raisedForearm = Vec3 {0.05f, 1.f, 0.35f};
constexpr auto armAhead = Vec3 {0.f, 0.f, 1.f};

// The right arm moves; all else stands as the library does in rest.
Model armPerformer(const Vector<ArmKey>& keys)
{
    auto model = takeLibrary();
    model.animations.clear();

    auto arm = Array<int, 3> {findNode(model, nodeNameOf(BodyJoint::RightUpperArm)),
                              findNode(model, nodeNameOf(BodyJoint::RightLowerArm)),
                              findNode(model, nodeNameOf(BodyJoint::RightHand))};
    auto animation = Animation {.name = "arm"};

    for (int i = 0; i < 2; ++i)
    {
        animation.channels.add({.samplerIndex = i,
                                .nodeIndex = arm[i],
                                .path = AnimationPath::Rotation});
        animation.samplers.add({.components = 4});
    }

    for (const auto& key: keys)
    {
        auto pose = restPose(model);
        auto shaper = PoseShaper {model, pose};

        for (int i = 0; i < 2; ++i)
        {
            auto bone =
                normalize(shaper.positionOf(arm[i + 1]) - shaper.positionOf(arm[i]));
            shaper.turn(
                arm[i],
                turnBetween(bone, normalize(i == 0 ? key.upper : key.lower)));

            const auto& turn = pose.locals[arm[i]].rotation;
            auto& sampler = animation.samplers[i];
            sampler.times.add(key.time);
            sampler.values.add({turn.x, turn.y, turn.z, turn.w});
        }
    }

    model.animations.add(animation);
    return model;
}
} // namespace

auto tPlacesOfJoints = test("TakeAnalysis/placesJointsWhereTheTakePutsThem") = []
{
    const auto& model = takeLibrary();
    auto take = libraryTake("cmu_135_04");
    const auto& animation = model.animations[findAnimation(model, "cmu_135_04")];

    for (auto time: {0.f, 2.f, 5.3f})
    {
        auto moment = take.at(time);
        auto places = jointPlaces(take.getRig(), moment.body);
        auto worlds = worldMatrices(model, animatedPose(model, animation, time));

        for (auto joint: bodyJoints())
            check(near(moment.footing.toWorld(places.of(joint)),
                       transformPoint(worlds[take.getRig().nodeOf(joint)], {}),
                       2e-3f));
    }
};

auto tFindsKicks = test("TakeAnalysis/findsTheFrontKicks") = []
{
    const auto& analysis = analysisOf("cmu_135_04");
    auto highKicks = 0;
    auto fastestKick = 0.f;
    auto fastestHand = 0.f;
    checkInOrder(analysis);

    for (const auto& strike: analysis.strikes)
    {
        auto& fastest = isHand(strike.limb) ? fastestHand : fastestKick;
        fastest = std::max(fastest, strike.speed);

        if (!isHand(strike.limb) && strike.path == StrikePath::Straight
            && strike.place.y > 0.8f && strike.place.z > 0.6f)
        {
            ++highKicks;
            check(strike.extension > 0.8f);

            for (const auto& plant: analysis.planted)
                check(plant.foot != strike.limb
                      || !plant.time.contains(strike.contact));
        }
    }

    check(highKicks >= 2);
    check(fastestHand < fastestKick);
};

auto tFindsPunches = test("TakeAnalysis/findsThePunches") = []
{
    const auto& sequence = analysisOf("cmu_144_20");
    checkInOrder(sequence);
    check(countHands(sequence) >= 4);

    const auto& boxing = analysisOf("cmu_14_01");
    checkInOrder(boxing);
    check(countHands(boxing) >= 20);

    for (auto foot: {BodyLimb::LeftFoot, BodyLimb::RightFoot})
        check(secondsStanding(boxing, foot) > boxing.duration * 0.5f);
};

auto tPlantedFeetStay = test("TakeAnalysis/plantedFeetStayInPlace") = []
{
    for (const auto* name: {"cmu_135_04", "cmu_144_20"})
    {
        const auto& analysis = analysisOf(name);
        auto take = libraryTake(name);
        check(!analysis.planted.empty());

        for (const auto& plant: analysis.planted)
        {
            auto ball = plant.foot == BodyLimb::LeftFoot ? BodyJoint::LeftBall
                                                         : BodyJoint::RightBall;

            for (auto time = plant.time.start; time < plant.time.end; time += 0.05f)
            {
                auto moment = take.at(time);
                auto places = jointPlaces(take.getRig(), moment.body);
                check(near(
                    moment.footing.toWorld(places.of(ball)), plant.place, 0.04f));
            }
        }
    }
};

auto tFindsTheThrust = test("TakeAnalysis/findsOneThrustOfAnArm") = []
{
    auto performer = armPerformer({{0.f, hangingArm, raisedForearm},
                                   {1.f, hangingArm, raisedForearm},
                                   {1.1f, armAhead, armAhead},
                                   {1.4f, hangingArm, raisedForearm},
                                   {2.f, hangingArm, raisedForearm}});
    auto analysis = analyseTake(MotionTake {performer, 0});
    check(analysis.strikes.size() == 1);

    const auto& strike = analysis.strikes[0];
    check(strike.limb == BodyLimb::RightHand);
    check(strike.kind == StrikeKind::Strike);
    check(strike.path == StrikePath::Straight);
    check(near(strike.start, 1.f, 0.04f));
    check(near(strike.contact, 1.1f, 0.03f));
    check(near(strike.end, 1.4f, 0.05f));
    check(strike.extension > 0.97f);
    check(strike.direction.z > 0.6f);
    check(strike.place.z > 0.4f);
    check(strike.place.x < 0.f);

    auto swapped = mirrored(analysis);
    check(swapped.strikes[0].limb == BodyLimb::LeftHand);
    check(near(swapped.strikes[0].place.x, -strike.place.x));
    check(near(swapped.strikes[0].contact, strike.contact));
};

auto tMirrorsThePlants = test("TakeAnalysis/mirrorsThePlacesOfTheTake") = []
{
    auto take = libraryTake("cmu_144_20");
    auto swapped = mirrored(analysisOf("cmu_144_20"));
    const auto& strike = swapped.strikes[0];
    auto wrist = strike.limb == BodyLimb::LeftHand ? BodyJoint::LeftHand
                                                   : BodyJoint::RightHand;
    auto moment = take.at(strike.contact, TakeSide::Mirrored);
    auto places = jointPlaces(take.getRig(), moment.body);
    check(isHand(strike.limb));
    check(near(places.of(wrist), strike.place, 0.02f));

    const auto& plant = swapped.planted[0];
    auto ball = plant.foot == BodyLimb::LeftFoot ? BodyJoint::LeftBall
                                                 : BodyJoint::RightBall;
    auto standing = take.at(plant.time.start, TakeSide::Mirrored);
    check(near(
        standing.footing.toWorld(jointPlaces(take.getRig(), standing.body).of(ball)),
        plant.place,
        0.05f));
};

auto tFindsThePause = test("TakeAnalysis/findsThePause") = []
{
    auto keys = Vector<ArmKey> {};

    for (int i = 0; i <= 4; ++i)
    {
        auto isOut = i % 2 == 1;
        auto key = ArmKey {.time = static_cast<float>(i) * 0.25f,
                           .upper = isOut ? armAhead : hangingArm,
                           .lower = isOut ? armAhead : raisedForearm};
        keys.add(key);
    }

    for (int i = 0; i <= 4; ++i)
    {
        auto key = keys[i];
        key.time += 2.f;
        keys.add(key);
    }

    auto performer = armPerformer(keys);
    auto analysis = analyseTake(MotionTake {performer, 0});
    check(analysis.still.size() == 1);
    check(near(analysis.still[0].time.start, 1.f, 0.05f));
    check(near(analysis.still[0].time.end, 2.f, 0.05f));
    check(analysis.still[0].upright > 0.9f);
};

auto tCatalogueInOrder = test("TakeAnalysis/describesATakeInOrderOfTime") = []
{
    auto text = describeTake("cmu_14_01", analysisOf("cmu_14_01"));
    check(text.starts_with("cmu_14_01: "));
    check(text.find("strike") != std::string::npos);
    check(text.find("left foot stands") != std::string::npos);
    check(std::count(text.begin(), text.end(), '\n') <= 90);
};

auto tFindsTheFloor = test("TakeAnalysis/findsTheFallToTheFloor") = []
{
    auto isLow = [](const GroundlessMoment& moment)
    { return moment.kind == GroundlessKind::Low; };
    const auto& fall = analysisOf("cmu_90_16").groundless;
    const auto& kicks = analysisOf("cmu_135_04").groundless;
    check(std::any_of(fall.begin(), fall.end(), isLow));
    check(std::none_of(kicks.begin(), kicks.end(), isLow));
};

auto tAnalysesRest = test("TakeAnalysis/findsNothingInAnEmptyTake") = []
{
    auto analysis = analyseTake(MotionTake {takeLibrary(), -1});
    check(analysis.duration == 0.f);
    check(analysis.strikes.empty());
    check(analysis.planted.empty());
    check(analysis.groundless.empty());
};
