#include "TestHelpers.h"

#include <cmath>
#include <functional>
#include <string>
#include <utility>

using namespace nano;
using namespace EACPModels;

namespace
{
constexpr auto humanFrame = 1.f / 60.f;
constexpr auto humanDegree = 0.01745329f;

const Model& humanClips()
{
    static const auto model = []
    {
        auto imported = importModel(TestHelpers::ownAsset("HumanMoves.glb"));
        check(imported.model.has_value(), imported.error);
        return imported.model ? *imported.model : Model {};
    }();
    return model;
}

// Someone with longer legs than the performer's.
Model longLeggedModel()
{
    constexpr auto longer = 1.1f;

    auto result = humanClips();
    auto rig = makeBodyRig(result);
    auto legHeight = rig.positionOf(BodyJoint::LeftThigh).y
                     - rig.positionOf(BodyJoint::LeftFoot).y;
    auto pose = restPose(result);
    auto shaper = PoseShaper {result, pose};
    auto pelvis = rig.nodeOf(BodyJoint::Pelvis);
    auto raised = Vec3 {0.f, legHeight * (longer - 1.f), 0.f};
    shaper.setPosition(pelvis, shaper.positionOf(pelvis) + raised);

    for (auto joint: {BodyJoint::LeftCalf,
                      BodyJoint::LeftFoot,
                      BodyJoint::RightCalf,
                      BodyJoint::RightFoot})
    {
        auto& place = pose.locals[rig.nodeOf(joint)].translation;
        place = place * longer;
    }

    for (int i = 0; i < result.nodes.size(); ++i)
        result.nodes[i].local = pose.locals[i];

    return result;
}

const Model& humanModel()
{
    static const auto model = longLeggedModel();
    return model;
}

const BodyRig& humanRig()
{
    static const auto rig = makeBodyRig(humanModel());
    return rig;
}

PlayOptions looped(float from, float to)
{
    return {.loop = TimeSpan {.start = from, .end = to}};
}

PlayOptions humanIdle()
{
    return looped(1.f, 6.f);
}

PlayOptions humanWalk()
{
    return looped(0.25f, 2.93f);
}

BodyPlaces shownPlaces(const HumanPerformer& human)
{
    auto pose = human.getPose();
    auto shaper = PoseShaper {humanModel(), pose};
    auto placement = human.getPlacement();
    auto result = BodyPlaces {};

    for (auto joint: bodyJoints())
        result.of(joint) =
            transformPoint(placement, shaper.positionOf(humanRig().nodeOf(joint)));

    return result;
}

// What the eye would catch, measured on the joints as they are drawn. A jump is how
// far something is from where it would be had it kept its speed, in metres a frame.
class MotionWatch
{
public:
    explicit MotionWatch(const HumanPerformer& humanToWatch)
        : human(humanToWatch)
    {
    }

    void look()
    {
        auto places = shownPlaces(human);
        auto root = human.getRoot().position;

        if (frames >= 2)
        {
            auto jump = [](const Vec3& now, const Vec3& before, const Vec3& earlier)
            { return length(now - before * 2.f + earlier); };

            for (auto joint: bodyJoints())
            {
                auto isLeg = joint >= BodyJoint::LeftCalf;
                auto& most = isLeg ? legJump : bodyJump;
                auto now =
                    jump(places.of(joint), before.of(joint), earlier.of(joint));

                if (now > most && !isLeg)
                    furthestJoint = std::string {nodeNameOf(joint)} + " in frame "
                                    + std::to_string(frames);

                most = std::max(most, now);
            }

            rootJump = std::max(rootJump, jump(root, rootBefore, rootEarlier));
        }

        watchFoot(0, places.of(BodyJoint::LeftBall));
        watchFoot(1, places.of(BodyJoint::RightBall));

        earlier = before;
        before = places;
        rootEarlier = rootBefore;
        rootBefore = root;
        ++frames;
    }

    // A knee gives way faster than anything else, most of all in a walk that is
    // cut off halfway through a stride.
    static constexpr auto legLimit = 0.025f;
    static constexpr auto cutOffLegLimit = 0.035f;

    void expectSmooth(float furthestLegJump = legLimit) const
    {
        check(frames > 2);
        check(legJump < furthestLegJump,
              "no leg joint jumps: " + std::to_string(legJump));
        check(bodyJump < 0.015f,
              "nothing else jumps: " + furthestJoint + " "
                  + std::to_string(bodyJump));
        check(rootJump < 0.005f, "nor does the root: " + std::to_string(rootJump));
    }

    void expectPlanted(int leastContacts) const
    {
        check(contacts >= leastContacts,
              "the feet land: " + std::to_string(contacts));
        check(furthestSlide < 0.005f,
              "planted feet stay: " + std::to_string(furthestSlide));
        check(furthestGraze < 0.02f,
              "no foot skims the ground: " + std::to_string(furthestGraze));
        check(lowestBall > restingBall() - 0.005f,
              "or sinks into it: " + std::to_string(lowestBall));
    }

private:
    static float restingBall()
    {
        return humanRig().positionOf(BodyJoint::LeftBall).y;
    }

    void watchFoot(int foot, const Vec3& ball)
    {
        constexpr auto touchesBelow = 0.003f;

        auto stays = [&](bool isOn, bool& wasOn, Vec3& place, float& furthest)
        {
            if (isOn && !wasOn)
                place = ball;

            if (isOn)
                furthest = std::max(furthest, length(ball - place));

            wasOn = isOn;
        };

        auto isPlanted = human.isPlanted(foot);
        contacts += isPlanted && !wasPlanted[foot];
        stays(isPlanted, wasPlanted[foot], landed[foot], furthestSlide);
        stays(ball.y < restingBall() + touchesBelow,
              wasLow[foot],
              touched[foot],
              furthestGraze);
        lowestBall = std::min(lowestBall, ball.y);
    }

    const HumanPerformer& human;
    int frames = 0;
    int contacts = 0;
    float legJump = 0.f;
    float bodyJump = 0.f;
    std::string furthestJoint;
    float rootJump = 0.f;
    float furthestSlide = 0.f;
    float furthestGraze = 0.f;
    float lowestBall = 1.f;

    BodyPlaces before;
    BodyPlaces earlier;
    Vec3 rootBefore {};
    Vec3 rootEarlier {};
    Array<Vec3, 2> landed {};
    Array<Vec3, 2> touched {};
    Array<bool, 2> wasPlanted {};
    Array<bool, 2> wasLow {};
};

void act(
    HumanPerformer& human,
    float seconds,
    const std::function<void()>& eachFrame = [] {})
{
    auto frames = std::lround(seconds / humanFrame);

    for (int i = 0; i < frames; ++i)
    {
        human.advance(humanFrame);
        eachFrame();
    }
}

HumanPerformer standingHuman(std::uint64_t seed = 3)
{
    auto human = HumanPerformer {humanModel(), humanClips(), {}, seed};
    check(human.play("idle", humanIdle()));
    return human;
}

// Up is positive.
float headPitchOf(const HumanPerformer& human)
{
    auto pose = human.getPose();
    auto head = humanRig().nodeOf(BodyJoint::Head);
    auto turn = PoseShaper {humanModel(), pose}.rotationOf(head)
                * humanRig().rotationOf(BodyJoint::Head).inverse();
    return std::asin((turn * Vec3 {0.f, 0.f, 1.f}).y);
}

struct HeadPitch
{
    float average = 0.f;
    float range = 0.f;
};

HeadPitch headPitchDuring(std::string_view clip,
                          const PlayOptions& options,
                          bool levelHead)
{
    auto human =
        HumanPerformer {humanModel(), humanClips(), {.levelHead = levelHead}};
    human.play(clip, options);

    auto sum = 0.f;
    auto lowest = 10.f;
    auto highest = -10.f;
    auto count = 0;
    auto look = [&]
    {
        auto pitch = headPitchOf(human);
        sum += pitch;
        lowest = std::min(lowest, pitch);
        highest = std::max(highest, pitch);
        ++count;
    };
    act(human, 5.f, look);
    return {.average = sum / static_cast<float>(count), .range = highest - lowest};
}

auto tHumanLoopHolds = test("HumanPerformer/aStandingFootLastsAcrossTheSeam") = []
{
    constexpr auto seam = 2.93f;

    auto fit = BodyFit {humanClips(), humanModel()};
    auto clip = TravellingClip {humanClips(),
                                findAnimation(humanClips(), "walk"),
                                fit,
                                TimeSpan {.start = 0.25f, .end = seam}};
    const auto* before = clip.holdAt(0, seam - 0.1f);
    const auto* after = clip.holdAt(0, seam + 0.25f);

    check(before != nullptr && after != nullptr);

    if (before != nullptr && after != nullptr)
        check(TestHelpers::near(before->place, after->place, 1e-4f));
};

auto tHumanWalksAndStops = test("HumanPerformer/walksAndStopsWithoutAJump") = []
{
    auto human = standingHuman();
    auto watch = MotionWatch {human};
    auto look = [&] { watch.look(); };

    act(human, 1.f, look);
    human.play("walk_start_ahead");
    act(human, 1.3f, look);
    human.play("walk", humanWalk());
    act(human, 3.1f, look);
    human.play("walk_stop");
    act(human, 2.2f, look);
    human.play("idle", humanIdle());
    act(human, 1.5f, look);

    watch.expectSmooth();
    watch.expectPlanted(11);
    check(human.getSpeed() < 0.05f, "stands at the end");
};

auto tHumanCuts = test("HumanPerformer/anyClipMayFollowAnyOther") = []
{
    auto human = standingHuman();
    auto watch = MotionWatch {human};
    auto look = [&] { watch.look(); };

    act(human, 0.5f, look);
    human.play("walk", humanWalk());
    act(human, 2.15f, look);
    human.play("idle", humanIdle());
    act(human, 1.2f, look);
    human.play("walk_start_left");
    act(human, 2.8f, look);
    human.play("walk_turn_right");
    act(human, 0.2f, look);
    human.play("idle", humanIdle());
    act(human, 0.2f, look);
    human.play("walk", humanWalk());
    act(human, 1.5f, look);

    watch.expectSmooth(MotionWatch::cutOffLegLimit);
    watch.expectPlanted(12);
};

auto tHumanStopsAnywhere = test("HumanPerformer/stopsFromAnyMomentOfAStride") = []
{
    auto human = standingHuman();
    auto watch = MotionWatch {human};

    for (int i = 0; i < 8; ++i)
    {
        human.play("walk", humanWalk());
        act(human,
            WeightTransferSettings {}.setOffSeconds + 1.f
                + 0.15f * static_cast<float>(i),
            [&] { watch.look(); });
        human.play("idle", humanIdle());
        act(human, 0.9f, [&] { watch.look(); });
    }

    watch.expectSmooth(MotionWatch::cutOffLegLimit);
    watch.expectPlanted(29);
};

auto tHumanStraight = test("HumanPerformer/tenWalkLoopsGoStraight") = []
{
    constexpr auto round = 2.68f;
    constexpr auto rounds = 10.f;

    auto human = HumanPerformer {humanModel(), humanClips()};
    human.placeAt({.position = {3.f, 0.f, -2.f}, .heading = 0.5f});
    human.play("walk", humanWalk());

    act(human, round);
    auto first = human.getRoot();
    auto watch = MotionWatch {human};
    act(human, round * rounds, [&] { watch.look(); });
    auto last = human.getRoot();
    auto way = last.position - first.position;
    auto astray = std::atan2(way.x, way.z) - 0.5f;

    check(length(way) > 20.f, "keeps travelling");
    check(std::abs(astray) < 2.f * humanDegree,
          "straight ahead of where it faced: " + std::to_string(astray));
    check(std::abs(last.heading - first.heading) < humanDegree, "facing the same");
    watch.expectSmooth();
    watch.expectPlanted(38);
};

auto tHumanSway = test("HumanLayers/swayFollowsSpeed") = []
{
    auto human = standingHuman();
    act(human, 0.5f);
    check(human.getSway() > 0.95f, "shifts its weight while it stands");

    human.play("walk", humanWalk());
    act(human, 2.f);
    check(human.getSpeed() > 0.7f);
    check(human.getSway() < 0.01f, "not while it walks");

    human.play("idle", humanIdle());
    auto last = human.getSway();
    auto steepest = 0.f;
    auto look = [&]
    {
        steepest = std::max(steepest, std::abs(human.getSway() - last));
        last = human.getSway();
    };
    act(human, 2.5f, look);
    check(last > 0.95f, "and again once it stands");
    check(steepest < 0.05f, "little by little");
};

auto tHumanHead = test("HumanLayers/neutralHeadIsLevel") = []
{
    for (auto isWalk: {false, true})
    {
        auto clip = isWalk ? "walk" : "idle";
        auto options = isWalk ? humanWalk() : humanIdle();
        auto captured = headPitchDuring(clip, options, false);
        auto level = headPitchDuring(clip, options, true);

        check(captured.average < -10.f * humanDegree, "the capture looks down");
        check(std::abs(level.average) < 3.f * humanDegree,
              "level: " + std::to_string(level.average));
        check(TestHelpers::near(captured.range, level.range, 2.f * humanDegree),
              "with its own movement");
    }
};

auto tHumanSeed = test("HumanPerformer/sameSeedSameMotion") = []
{
    auto perform = [](std::uint64_t seed)
    {
        auto human = standingHuman(seed);
        act(human, 1.f);
        human.play("walk", humanWalk());
        human.lookAt({2.f, 1.5f, 3.f});
        act(human, 1.f);
        return shownPlaces(human);
    };

    auto furthest = [](const BodyPlaces& a, const BodyPlaces& b)
    {
        auto result = 0.f;

        for (auto joint: bodyJoints())
            result = std::max(result, length(a.of(joint) - b.of(joint)));

        return result;
    };

    auto first = perform(5);
    check(furthest(first, perform(5)) == 0.f, "the same again");
    check(furthest(first, perform(6)) > 1e-4f, "someone else moves differently");
};

auto tHumanPlaced = test("HumanPerformer/goesOnFromWhereItIsPlaced") = []
{
    auto human = standingHuman();
    auto footing = Footing {.position = {5.f, 0.f, 1.f}, .heading = -1.f};
    human.placeAt(footing);
    check(TestHelpers::near(human.getRoot().position, footing.position, 1e-4f));
    check(TestHelpers::near(human.getRoot().heading, -1.f, 0.05f));

    check(!human.play("no such clip"), "a clip it lacks");
    human.play("walk", humanWalk());
    act(human, 0.1f);
    check(TestHelpers::near(human.getRoot().position, footing.position, 0.15f),
          "no jump to where the clip starts");

    act(human, 2.f);
    auto way = human.getRoot().position - footing.position;
    auto ahead = Footing {.heading = footing.heading}.toWorld({0.f, 0.f, 1.f});
    check(dot(normalize(way), ahead) > 0.99f, "walks ahead");
};

// How suddenly the knees change speed, in degrees a second squared.
Array<float, 2> kneeBendsOf(const HumanPerformer& human)
{
    using enum BodyJoint;

    auto places = shownPlaces(human);
    auto bendOf = [&](BodyJoint hip, BodyJoint knee, BodyJoint ankle)
    {
        auto thigh = normalize(places.of(knee) - places.of(hip));
        auto shin = normalize(places.of(ankle) - places.of(knee));
        return std::acos(std::min(dot(thigh, shin), 1.f)) / humanDegree;
    };

    return {bendOf(LeftThigh, LeftCalf, LeftFoot),
            bendOf(RightThigh, RightCalf, RightFoot)};
}

class KneeWatch
{
public:
    explicit KneeWatch(const HumanPerformer& humanToWatch)
        : human(humanToWatch)
    {
    }

    void look()
    {
        auto bends = kneeBendsOf(human);

        for (int i = 0; frames >= 2 && i < 2; ++i)
        {
            auto change = bends[i] - 2.f * before[i] + earlier[i];
            hardest = std::max(hardest, std::abs(change) / humanFrame / humanFrame);
        }

        earlier = before;
        before = bends;
        ++frames;
    }

    float getHardest() const { return hardest; }

private:
    const HumanPerformer& human;
    int frames = 0;
    float hardest = 0.f;
    Array<float, 2> before {};
    Array<float, 2> earlier {};
};

struct HumanJoin
{
    const char* clip = "";
    float from = 0.f;
    float seconds = 0.f;
    const char* next = "";
    PlayOptions options {};
    // The hardest change before the knees were eased.
    float hardestBefore = 0.f;
};

float hardestKneeAfter(const HumanJoin& join)
{
    auto human = HumanPerformer {humanModel(), humanClips()};
    human.play(join.clip, {.from = join.from});
    act(human, join.seconds);

    auto knees = KneeWatch {human};
    human.play(join.next, join.options);
    act(human, 2.f, [&] { knees.look(); });
    return knees.getHardest();
}

PlayOptions walkJoinedAt(float from)
{
    auto options = humanWalk();
    options.from = from;
    return options;
}

auto tHumanKnees = test("HumanPerformer/kneesChangeSpeedGentlyAfterAJoin") = []
{
    constexpr auto factor = 1.5f;

    const auto joins = Vector<HumanJoin> {
        {"walk_turn_left", 0.f, 4.5f, "walk", walkJoinedAt(0.63f), 25445.f},
        {"walk_turn_left", 0.f, 4.5f, "walk", walkJoinedAt(0.37f), 16497.f},
        {"walk", 0.25f, 2.5f, "walk_turn_left", {.from = 0.f}, 24308.f},
        {"walk_start_left", 0.f, 1.f, "walk", walkJoinedAt(1.77f), 16012.f}};

    for (const auto& join: joins)
    {
        auto hardest = hardestKneeAfter(join);
        check(hardest * factor < join.hardestBefore,
              std::string {join.clip} + " to " + join.next + ": "
                  + std::to_string(hardest) + ", before "
                  + std::to_string(join.hardestBefore));
    }
};

// The steps of each take as long in all, and the knees are compared after them.
float kneesApart(const Vector<float>& stepsOfOne, const Vector<float>& stepsOfOther)
{
    auto one = HumanPerformer {humanModel(), humanClips()};
    auto other = HumanPerformer {humanModel(), humanClips()};
    one.play("walk", humanWalk());
    other.play("walk", humanWalk());
    auto furthest = 0.f;

    for (int i = 0; i < 80; ++i)
    {
        for (auto step: stepsOfOne)
            one.advance(step);

        for (auto step: stepsOfOther)
            other.advance(step);

        auto bends = kneeBendsOf(one);
        auto others = kneeBendsOf(other);

        for (int knee = 0; knee < 2; ++knee)
            furthest = std::max(furthest, std::abs(bends[knee] - others[knee]));
    }

    return furthest;
}

auto tHumanUnevenFrames = test("HumanPerformer/kneesBendAlikeInUnevenFrames") = []
{
    constexpr auto sliver = 1e-5f;
    constexpr auto frame = humanFrame;

    auto bySliver =
        kneesApart({frame, 2.f * frame}, {frame, sliver, 2.f * frame - sliver});
    check(bySliver < 1.f, "a sliver: " + std::to_string(bySliver) + " degrees");

    // A longer frame sees a foot leave or land up to a frame later, and the knee of
    // a walk turns by up to 10 degrees in one.
    auto byLength = kneesApart({frame, frame, frame}, {frame, 2.f * frame});
    check(byLength < 10.f, "uneven: " + std::to_string(byLength) + " degrees");
};

auto tHumanSetsOff = test("HumanLayers/movesItsWeightBeforeTheFirstStep") = []
{
    for (auto from: {0.25f, 1.6f})
    {
        auto human = standingHuman();
        human.setBreathingAmount(0.f);
        act(human, 1.f);

        auto watch = MotionWatch {human};
        auto stood = shownPlaces(human);
        auto feet = Array<Vec3, 2> {human.getFootPlace(0), human.getFootPlace(1)};
        auto seconds = 0.f;
        human.play("walk", walkJoinedAt(from));

        while (human.isPlanted(0) && human.isPlanted(1) && seconds < 1.f)
        {
            act(human, humanFrame, [&] { watch.look(); });
            seconds += humanFrame;
        }

        auto stands = human.isPlanted(0) ? 0 : 1;
        auto steps = 1 - stands;
        auto way = normalize(feet[stands] - feet[steps]);
        auto apart = length(feet[stands] - feet[steps]);
        auto leaves = shownPlaces(human);
        auto moved = leaves.of(BodyJoint::Pelvis) - stood.of(BodyJoint::Pelvis);
        auto heel = steps == 0 ? BodyJoint::LeftFoot : BodyJoint::RightFoot;
        auto chest = leaves.of(BodyJoint::UpperSpine) - leaves.of(BodyJoint::Pelvis);
        auto upright = stood.of(BodyJoint::UpperSpine) - stood.of(BodyJoint::Pelvis);

        check(seconds > 0.4f && seconds < 0.65f,
              "takes its time: " + std::to_string(seconds));
        check(dot(moved, way) > 0.1f * apart && dot(moved, way) < 0.45f * apart,
              "towards the standing foot: " + std::to_string(dot(moved, way)));
        check(chest.z > upright.z + 0.005f, "leans ahead");
        check(leaves.of(heel).y > stood.of(heel).y + 0.015f, "its heel comes up");

        act(human, 2.f, [&] { watch.look(); });
        watch.expectSmooth();
        watch.expectPlanted(4);
        check(human.getSpeed() > 0.6f, "and walks");
    }
};

auto tHumanSetsOffAtOnce = test("HumanLayers/setsOffAtOnceIfAskedTo") = []
{
    auto human = HumanPerformer {
        humanModel(), humanClips(), {.weight = {.setOffSeconds = 0.f}}};
    human.play("idle", humanIdle());
    act(human, 0.5f);
    human.play("walk", humanWalk());
    check(!human.isSettingOff());
    check(human.getAnimation() == findAnimation(humanClips(), "walk"));
};

auto tHumanChangesItsMind = test("HumanLayers/mayStayAfterAll") = []
{
    auto human = standingHuman();
    act(human, 0.5f);
    auto watch = MotionWatch {human};
    auto stood = human.getRoot().position;

    human.play("walk", humanWalk());
    check(human.isSettingOff());
    act(human, 0.3f, [&] { watch.look(); });
    human.play("idle", humanIdle());
    check(!human.isSettingOff());
    act(human, 2.f, [&] { watch.look(); });

    watch.expectSmooth();
    watch.expectPlanted(0);
    check(TestHelpers::near(human.getRoot().position, stood, 0.05f));
};

auto tHumanSettles = test("HumanLayers/swingsOutOverItsFeetAsItStops") = []
{
    auto stop = [](const WeightTransferSettings& weight)
    {
        auto human =
            HumanPerformer {humanModel(), humanClips(), {.weight = weight}, 3};
        human.play("walk", humanWalk());
        act(human, 2.15f);
        human.play("idle", humanIdle());
        auto places = Vector<Vec3> {};
        act(human,
            3.5f,
            [&] { places.add(shownPlaces(human).of(BodyJoint::Pelvis)); });
        return places;
    };

    auto settles = stop({});
    auto freezes = stop({.settleAhead = 0.f, .settleLean = 0.f});
    auto furthest = 0.f;
    auto back = 0.f;

    for (int i = 0; i < settles.size(); ++i)
    {
        auto ahead = settles[i].z - freezes[i].z;
        furthest = std::max(furthest, ahead);
        back = std::min(back, ahead);
    }

    check(furthest > 0.014f && furthest < 0.028f,
          "overshoots: " + std::to_string(furthest));
    check(back < -0.0015f && back > -0.3f * furthest,
          "swings back a little too far: " + std::to_string(back));
    check(length(settles.back() - freezes.back()) < 0.001f, "and comes to rest");
};

auto tHumanArms = test("HumanLayers/armsSwingAboutAsFar") = []
{
    struct Swings
    {
        ArmBalance measured {humanModel()};
        Array<Vector<ArmAngles>, 2> angles;
    };

    auto walk = [](float balance)
    {
        auto human =
            HumanPerformer {humanModel(), humanClips(), {.armBalance = balance}, 3};
        human.setBreathingAmount(0.f);
        human.setGazeAmount(0.f);
        human.play("walk", humanWalk());

        auto result = Swings {};
        act(human,
            2.68f,
            [&]
            {
                result.measured.measure(human.getPose());

                for (int i = 0; i < 2; ++i)
                    result.angles[i].add(
                        result.measured.anglesOf(human.getPose(), i));
            });
        return result;
    };

    auto ratioOf = [](const Swings& swings, float ArmAngles::* angle)
    {
        return swings.measured.swingOf(0).*angle / swings.measured.swingOf(1).*angle;
    };

    auto furthestOut = [](const Vector<ArmAngles>& angles)
    {
        auto furthest = 0;

        for (int i = 0; i < angles.size(); ++i)
        {
            if (angles[i].out > angles[furthest].out)
                furthest = i;
        }

        return furthest;
    };

    auto captured = walk(0.f);
    auto evened = walk(HumanPerformerSettings {}.armBalance);
    auto before = ratioOf(captured, &ArmAngles::out);
    auto after = ratioOf(evened, &ArmAngles::out);

    check(before > 1.5f,
          "the capture's left arm goes wide: " + std::to_string(before));
    check(after > 1.05f && after < 1.3f, "less so: " + std::to_string(after));

    for (auto angle: {&ArmAngles::ahead, &ArmAngles::elbow})
    {
        auto ratio = ratioOf(evened, angle);
        check(ratio > 0.75f && ratio < 1.33f, std::to_string(ratio));
    }

    for (int i = 0; i < 2; ++i)
        check(
            std::abs(furthestOut(captured.angles[i]) - furthestOut(evened.angles[i]))
                <= 1,
            "at the same moment");
};

float furthestTurned(const HumanPerformer& a, const HumanPerformer& b)
{
    auto furthest = 0.f;

    for (int i = 0; i < humanModel().nodes.size(); ++i)
    {
        const auto& one = a.getPose().locals[i];
        const auto& other = b.getPose().locals[i];
        furthest =
            std::max({furthest,
                      length(one.translation - other.translation),
                      length(one.scale - other.scale),
                      1.f
                          - std::abs(dot(one.rotation.xyz(), other.rotation.xyz())
                                     + one.rotation.w * other.rotation.w)});
    }

    return furthest;
}

auto tHumanLayers = test("HumanLayers/aLayerOfNoAmountIsNotThere") = []
{
    auto bare = HumanPerformerSettings {};
    bare.idle.breathDepth = 0.f;
    bare.idle.shiftDistance = 0.f;
    bare.idle.pelvisTilt = 0.f;
    bare.idle.pelvisTurn = 0.f;

    auto without = HumanPerformer {humanModel(), humanClips(), bare, 3};
    auto switchedOff = standingHuman();
    auto living = standingHuman();
    without.play("idle", humanIdle());

    for (auto* human: {&without, &switchedOff})
    {
        human->setBreathingAmount(human == &without ? 1.f : 0.f);
        human->setGazeAmount(0.f);
        human->setHandAmount(0.f);
        human->lookAt({2.f, 1.f, 1.f});
    }

    act(switchedOff, 2.f);
    act(without, 2.f);
    act(living, 2.f);

    check(furthestTurned(switchedOff, without) < 2e-5f,
          "as if it did not breathe: "
              + std::to_string(furthestTurned(switchedOff, without)));
    check(furthestTurned(switchedOff, living) > 1e-4f);

    for (auto weight: switchedOff.getFaceWeights().weights)
        check(weight == 0.f, "no blinks");

    auto rest = restPose(humanModel());

    for (auto* name: {"index_01_l", "middle_02_r", "thumb_01_l"})
    {
        auto node = findNode(humanModel(), name);
        check(switchedOff.getPose().locals[node].rotation
                  == rest.locals[node].rotation,
              "fingers at rest");
    }
};

void actInFrames(
    HumanPerformer& human,
    float seconds,
    const Vector<float>& frames,
    const std::function<void()>& eachFrame = [] {})
{
    constexpr auto rounding = 1e-4f;

    auto left = seconds;

    for (int i = 0; left > rounding; ++i)
    {
        auto frame = std::min(frames[i % frames.size()], left);
        human.advance(frame);
        left -= frame;
        eachFrame();
    }
}

const Vector<float>& evenFrames()
{
    static const auto frames = Vector<float> {humanFrame};
    return frames;
}

const Vector<float>& unevenFrames()
{
    static const auto frames =
        Vector<float> {0.011f, 0.034f, 0.006f, 0.019f, 0.05f, 0.008f};
    return frames;
}

// What the feet do from now on, as they are drawn.
class StandWatch
{
public:
    explicit StandWatch(const HumanPerformer& humanToWatch)
        : human(humanToWatch)
    {
        for (int i = 0; i < 2; ++i)
        {
            stood[i] = ballOf(i);
            facing[i] = footWayOf(i);
            isDown[i] = human.isPlanted(i);
        }
    }

    void look()
    {
        for (int i = 0; i < 2; ++i)
        {
            auto ball = ballOf(i);
            auto isDownNow = human.isPlanted(i);
            steps[i] += isDown[i] && !isDownNow;

            if (isDownNow && !isDown[i])
            {
                stood[i] = ball;
                facing[i] = footWayOf(i);
            }

            lift[i] = std::max(lift[i], ball.y - stood[i].y);

            if (isDownNow)
            {
                slide = std::max(slide, length(ball - stood[i]));
                auto along = std::min(dot(footWayOf(i), facing[i]), 1.f);
                turn = std::max(turn, std::acos(along));
            }

            isDown[i] = isDownNow;
        }
    }

    void expectStill() const
    {
        check(isDown[0] && isDown[1], "stands on both feet");
        check(steps[0] + steps[1] == 0, "takes no step");
        check(std::max(lift[0], lift[1]) < 0.005f,
              "lifts no foot: " + std::to_string(std::max(lift[0], lift[1])));
        expectPlanted();
    }

    void expectPlanted() const
    {
        check(slide < 0.005f, "slides no foot: " + std::to_string(slide));
        check(turn < 2.f * humanDegree,
              "nor turns one: " + std::to_string(turn / humanDegree));
    }

    Vec3 ballOf(int foot) const
    {
        return shownPlaces(human).of(foot == 0 ? BodyJoint::LeftBall
                                               : BodyJoint::RightBall);
    }

    Array<int, 2> steps {};
    Array<float, 2> lift {};
    float slide = 0.f;
    float turn = 0.f;

private:
    Vec3 footWayOf(int foot) const
    {
        auto ankle = shownPlaces(human).of(foot == 0 ? BodyJoint::LeftFoot
                                                     : BodyJoint::RightFoot);
        auto way = ballOf(foot) - ankle;
        way.y = 0.f;
        return normalize(way);
    }

    const HumanPerformer& human;
    Array<Vec3, 2> stood {};
    Array<Vec3, 2> facing {};
    Array<bool, 2> isDown {};
};

HumanPerformer stoppedHuman(float walked, const Vector<float>& frames)
{
    auto human = HumanPerformer {humanModel(), humanClips(), {}, 3};
    human.play("walk", humanWalk());
    actInFrames(human, walked, frames);
    human.play("walk_stop");
    actInFrames(human, 2.2f, frames);
    human.play("idle", humanIdle());
    return human;
}

auto tHumanKeepsStance = test("HumanStance/standsWhereItsFeetLanded") = []
{
    for (auto walked: {2.f, 2.5f, 3.1f})
    {
        for (const auto* frames: {&evenFrames(), &unevenFrames()})
        {
            auto human = stoppedHuman(walked, *frames);
            auto watch = StandWatch {human};
            actInFrames(human, 3.f, *frames, [&] { watch.look(); });
            watch.expectStill();
        }
    }
};

auto tHumanKeepsStanceOn = test("HumanStance/standsStillForManyLoops") = []
{
    auto human = stoppedHuman(2.f, evenFrames());
    auto watch = StandWatch {human};
    auto sum = Vec3 {};
    auto frames = 0;
    act(human,
        21.f,
        [&]
        {
            watch.look();
            sum += shownPlaces(human).of(BodyJoint::Pelvis)
                   - lerp(watch.ballOf(0), watch.ballOf(1), 0.5f);
            ++frames;
        });
    watch.expectStill();

    auto across = normalize(watch.ballOf(0) - watch.ballOf(1));
    auto aside = dot(sum * (1.f / static_cast<float>(frames)), across);
    check(std::abs(aside) < 0.02f,
          "over the middle of its feet: " + std::to_string(aside));
};

auto tHumanLeavesStance = test("HumanStance/walksOffFromWhereItStands") = []
{
    for (auto from: {0.25f, 1.6f})
    {
        auto human = stoppedHuman(2.f, evenFrames());
        act(human, 2.f);

        auto watch = MotionWatch {human};
        auto feet = StandWatch {human};
        human.play("walk", walkJoinedAt(from));
        act(human,
            2.5f,
            [&]
            {
                watch.look();
                feet.look();
            });

        watch.expectSmooth();
        watch.expectPlanted(4);
        check(feet.steps[0] + feet.steps[1] <= 5, "without an extra step");
        check(human.getSpeed() > 0.6f, "and walks");
    }
};

// The clips, and "wide", in which the one who idles has the legs spread.
Model clipsWithAWideStance()
{
    constexpr auto spread = 13.f * humanDegree;

    auto result = humanClips();
    auto wide = result.animations[findAnimation(result, "idle")];
    wide.name = "wide";

    auto rig = makeBodyRig(result);
    auto pose = restPose(result);
    auto shaper = PoseShaper {result, pose};

    auto turnJoint = [&](BodyJoint joint, float angle)
    {
        auto node = rig.nodeOf(joint);
        auto parent = shaper.rotationOf(result.nodes[node].parent);
        auto turn =
            parent.inverse() * Quat::fromAxisAngle({0.f, 0.f, 1.f}, angle) * parent;

        for (const auto& channel: wide.channels)
        {
            if (channel.nodeIndex != node || channel.path != AnimationPath::Rotation)
                continue;

            auto& values = wide.samplers[channel.samplerIndex].values;

            for (int i = 0; i + 3 < values.size(); i += 4)
            {
                auto turned =
                    turn
                    * Quat {values[i], values[i + 1], values[i + 2], values[i + 3]};
                values[i] = turned.x;
                values[i + 1] = turned.y;
                values[i + 2] = turned.z;
                values[i + 3] = turned.w;
            }
        }
    };

    turnJoint(BodyJoint::LeftThigh, spread);
    turnJoint(BodyJoint::LeftFoot, -spread);
    turnJoint(BodyJoint::RightThigh, -spread);
    turnJoint(BodyJoint::RightFoot, spread);
    result.animations.add(wide);
    return result;
}

auto tHumanAdjusts = test("HumanStance/leavesAWideStanceWithOneStep") = []
{
    const auto clips = clipsWithAWideStance();

    for (const auto* frames: {&evenFrames(), &unevenFrames()})
    {
        auto human = HumanPerformer {humanModel(), clips, {}, 3};
        human.play("wide", humanIdle());
        actInFrames(human, 1.f, *frames);

        auto feet = StandWatch {human};
        auto motion = MotionWatch {human};
        auto apart = length(feet.ballOf(0) - feet.ballOf(1));
        check(apart > 0.5f, "stands wide: " + std::to_string(apart));

        auto pelvis = [&] { return shownPlaces(human).of(BodyJoint::Pelvis); };
        auto look = [&]
        {
            feet.look();

            if (frames == &evenFrames())
                motion.look();
        };
        human.play("idle", humanIdle());
        actInFrames(human, 0.5f, *frames, look);
        check(feet.steps[0] + feet.steps[1] == 0, "waits a little");

        auto stood = pelvis();
        auto leaves = stood;
        auto lookForStep = [&]
        {
            if (feet.steps[0] + feet.steps[1] == 0)
                leaves = pelvis();

            look();
        };
        auto left = feet.ballOf(0);
        auto right = feet.ballOf(1);
        actInFrames(human, 4.5f, *frames, lookForStep);

        check(feet.steps[0] + feet.steps[1] == 1, "one step");
        auto steps = feet.steps[0] == 1 ? 0 : 1;
        auto toStanding = normalize(steps == 0 ? right - left : left - right);
        auto moved = dot(leaves - stood, toStanding);
        check(moved > 0.08f, "its weight goes first: " + std::to_string(moved));
        check(feet.lift[steps] > 0.01f && feet.lift[steps] < 0.04f,
              "a low one: " + std::to_string(feet.lift[steps]));
        check(feet.lift[1 - steps] < 0.005f, "the other foot stays");
        feet.expectPlanted();

        apart = length(feet.ballOf(0) - feet.ballOf(1));
        check(apart < 0.35f, "then stands at ease: " + std::to_string(apart));

        if (frames == &evenFrames())
            motion.expectSmooth();
    }
};

auto tHumanStandsAlike = test("HumanStance/standsAlikeAtAnyFrameRate") = []
{
    auto slow = stoppedHuman(2.f, {1.f / 30.f});
    auto fast = stoppedHuman(2.f, {1.f / 120.f});
    auto feetApart = 0.f;
    auto bodyApart = 0.f;

    for (int i = 0; i < 15; ++i)
    {
        actInFrames(slow, 0.2f, {1.f / 30.f});
        actInFrames(fast, 0.2f, {1.f / 120.f});
        auto a = shownPlaces(slow);
        auto b = shownPlaces(fast);

        for (auto joint: {BodyJoint::LeftBall, BodyJoint::RightBall})
            feetApart = std::max(feetApart, length(a.of(joint) - b.of(joint)));

        for (auto joint: {BodyJoint::Pelvis, BodyJoint::UpperSpine, BodyJoint::Head})
            bodyApart = std::max(bodyApart, length(a.of(joint) - b.of(joint)));
    }

    check(feetApart < 0.005f, "the feet: " + std::to_string(feetApart));
    check(bodyApart < 0.008f, "the body: " + std::to_string(bodyApart));
};

auto tHumanEnds = test("HumanPerformer/clipWithoutALoopEnds") = []
{
    auto human = HumanPerformer {humanModel(), humanClips()};
    human.play("walk_stop");
    check(!human.isFinished());
    act(human, 2.8f);
    check(human.isFinished());
    check(human.getSpeed() < 0.2f);
};

auto tHumanMarkedLoop = test("HumanPerformer/loopsWhereTheFileMarksIt") = []
{
    for (auto [clip, loop]:
         {std::pair {"walk", humanWalk()}, std::pair {"idle", looped(1.f, 18.f)}})
    {
        constexpr auto beforeTheSeam = 0.5f;

        auto marked = HumanPerformer {humanModel(), humanClips()};
        auto asked = HumanPerformer {humanModel(), humanClips()};
        loop.from = loop.loop->end - beforeTheSeam;
        marked.play(clip, {.from = loop.from});
        asked.play(clip, loop);

        act(marked, 2.f);
        act(asked, 2.f);

        check(!marked.isFinished());
        check(marked.getClipTime() == asked.getClipTime());
        check(furthestTurned(marked, asked) < 1e-6f);
    }
};

auto tHumanOnce = test("HumanPerformer/playsALoopOnceIfAskedTo") = []
{
    auto human = HumanPerformer {humanModel(), humanClips()};
    human.play("walk", {.once = true});
    act(human, 3.6f);
    check(human.isFinished());
};

auto tHumanPlacedPose = test("HumanPerformer/placedPoseIsWhereItStands") = []
{
    auto stage = makeGroundAndCube(false);
    auto firstNode = appendModel(stage, humanModel()).nodes;
    auto human = HumanPerformer {stage, humanClips(), {}, 3, firstNode};
    human.play("walk");
    human.placeAt({.position = {2.f, 0.f, -1.f}, .heading = 1.2f});
    act(human, 1.f);

    auto pose = human.getPose();
    auto placed = human.getPlacedPose();
    auto inModel = PoseShaper {stage, pose};
    auto inWorld = PoseShaper {stage, placed};

    for (int i = firstNode; i < stage.nodes.size(); ++i)
        check(length(transformPoint(human.getPlacement(), inModel.positionOf(i))
                     - inWorld.positionOf(i))
              < 1e-4f);

    for (int i = 0; i < firstNode; ++i)
        check(placed.locals[i].translation == pose.locals[i].translation,
              "the stage stays");
};

auto tHumanFreeFeet = test("HumanStance/feetNeedNotBeKept") = []
{
    auto walksOn = [](float footKeeping)
    {
        auto human = standingHuman();
        human.setFootKeepingAmount(footKeeping);
        act(human, 0.5f);
        human.play("walk_stop");
        act(human, 2.6f);
        human.play("idle");

        auto furthest = 0.f;
        act(human,
            1.f,
            [&]
            {
                auto places = shownPlaces(human);

                for (int i = 0; i < 2; ++i)
                {
                    auto ball = i == 0 ? BodyJoint::LeftBall : BodyJoint::RightBall;

                    if (human.isPlanted(i))
                        furthest = std::max(
                            furthest,
                            length(places.of(ball) - human.getFootPlace(i)));
                }
            });

        return furthest;
    };

    auto kept = walksOn(1.f);
    auto free = walksOn(0.f);
    check(kept < 0.005f, std::to_string(kept));
    check(free > 0.02f, std::to_string(free));
};

auto tHumanStillWeight = test("HumanLayers/breathesWithoutShiftingItsWeight") = []
{
    auto unshifted = HumanPerformerSettings {};
    unshifted.idle.shiftDistance = 0.f;
    unshifted.idle.pelvisTilt = 0.f;
    unshifted.idle.pelvisTurn = 0.f;

    auto without = HumanPerformer {humanModel(), humanClips(), unshifted, 3};
    without.play("idle", humanIdle());
    auto still = standingHuman();
    auto living = standingHuman();
    still.setWeightShiftAmount(0.f);

    for (auto* human: {&without, &still, &living})
        act(*human, 2.f);

    check(still.getSway() == 0.f);
    check(furthestTurned(still, without) < 2e-5f);
    check(furthestTurned(still, living) > 1e-4f);
};
} // namespace
