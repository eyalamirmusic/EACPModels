#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>

using namespace nano;
using namespace EACPModels;
using TestHelpers::hasSameTurns;

namespace
{
constexpr auto hairDegree = 0.01745329f;
constexpr auto hairChainCount = 8;
constexpr auto hairJointCount = 3;
constexpr auto turnDegrees = 60.f;
constexpr auto turnSeconds = 0.3f;

// From the right temple round the back to the left ear: the roots of a bob.
const Array<Vec3, hairChainCount>& hairRoots()
{
    static const auto roots =
        Array<Vec3, hairChainCount> {Vec3 {-0.093f, 1.519f, 0.053f},
                                     Vec3 {-0.096f, 1.519f, 0.034f},
                                     Vec3 {-0.079f, 1.519f, -0.002f},
                                     Vec3 {-0.058f, 1.519f, -0.023f},
                                     Vec3 {0.012f, 1.519f, -0.034f},
                                     Vec3 {0.066f, 1.519f, -0.017f},
                                     Vec3 {0.077f, 1.519f, -0.007f},
                                     Vec3 {0.075f, 1.519f, -0.001f}};
    return roots;
}

std::string hairName(int chain, int joint)
{
    return "hair_0" + std::to_string(chain + 1) + "_0" + std::to_string(joint + 1);
}

std::string tipName(int chain)
{
    return "tip_" + std::to_string(chain);
}

// Bones that point every which way, as exported ones do.
Model hairyModel(bool hasHair)
{
    auto model = Model {};
    auto places = Vector<Vec3> {};
    auto turns = Vector<Quat> {};

    auto add = [&](const std::string& name, int parent, const Vec3& place)
    {
        auto index = model.nodes.size();
        auto turn = Quat::fromAxisAngle(normalize(Vec3 {1.f, 0.4f, -0.3f}),
                                        static_cast<float>(index) * 0.7f);
        auto isRoot = parent < 0;
        auto above = isRoot ? Quat {} : turns[parent].conjugate();

        auto node = Node {};
        node.name = name;
        node.parent = parent;
        node.local.translation =
            above * (place - (isRoot ? Vec3 {} : places[parent]));
        node.local.rotation = normalize(above * turn);

        places.add(place);
        turns.add(turn);
        model.nodes.add(node);
        if (!isRoot)
            model.nodes[parent].children.add(index);

        return index;
    };

    auto chest = add("spine_03", -1, {0.f, 1.089f, 0.01f});
    auto neck = add("neck_01", chest, {0.f, 1.392f, 0.005f});
    auto head = add("head", neck, {0.f, 1.5f, 0.045f});
    add("upperarm_l", chest, {0.163f, 1.308f, 0.026f});
    add("upperarm_r", chest, {-0.163f, 1.308f, 0.026f});

    for (int i = 0; hasHair && i < hairChainCount; ++i)
    {
        auto parent = head;
        auto place = hairRoots()[i];

        for (int j = 0; j < hairJointCount; ++j)
        {
            parent = add(hairName(i, j), parent, place);
            place.y -= 0.036f;
        }

        add(tipName(i), parent, place);
    }

    return model;
}

const Model& hairy()
{
    static const auto model = hairyModel(true);
    return model;
}

int hairyNode(const std::string& name)
{
    return findNode(hairy(), name);
}

Pose withHeadTurned(float degrees, const Model& model = hairy())
{
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    shaper.turn(findNode(model, "head"),
                Quat::fromAxisAngle({0.f, 1.f, 0.f}, degrees * hairDegree));
    return pose;
}

// Starts at 0 and takes turnSeconds.
float headTurnAt(float time)
{
    auto amount = std::clamp(time / turnSeconds, 0.f, 1.f);
    return turnDegrees * amount * amount * (3.f - 2.f * amount);
}

using HairTips = Array<Vec3, hairChainCount>;

HairTips tipsIn(const Pose& pose, const Mat4& placement = {})
{
    static const auto nodes = []
    {
        auto result = Array<int, hairChainCount> {};
        for (int i = 0; i < hairChainCount; ++i)
            result[i] = hairyNode(tipName(i));
        return result;
    }();

    auto posed = worldMatrices(hairy(), pose);
    auto tips = HairTips {};
    for (int i = 0; i < hairChainCount; ++i)
        tips[i] = (placement * posed[nodes[i]]).column(3).xyz();
    return tips;
}

Pose swung(const HairSwing& hair, Pose pose)
{
    hair.applyTo(pose);
    return pose;
}

// From where the tips would be if the hair were stiff.
float largestTipSwing(const Pose& stiff, const Pose& loose)
{
    auto from = tipsIn(stiff);
    auto to = tipsIn(loose);
    auto largest = 0.f;
    for (int i = 0; i < hairChainCount; ++i)
        largest = std::max(largest, length(to[i] - from[i]));
    return largest;
}

float hairDegreesBetween(const Quat& a, const Quat& b)
{
    auto between = a.conjugate() * b;
    auto sine = length(Vec3 {between.x, between.y, between.z});
    return 2.f * std::atan2(sine, std::abs(between.w)) / hairDegree;
}

float largestBend(const Pose& pose, int joint)
{
    auto rest = restPose(hairy());
    auto largest = 0.f;
    for (int i = 0; i < hairChainCount; ++i)
    {
        auto node = hairyNode(hairName(i, joint));
        largest = std::max(largest,
                           hairDegreesBetween(pose.locals[node].rotation,
                                              rest.locals[node].rotation));
    }
    return largest;
}

float deepestInShapes(const HairSwing& hair, const Pose& pose)
{
    auto deepest = -1.f;
    for (const auto& tip: tipsIn(pose))
    {
        for (const auto& shape: hair.getShapes())
        {
            auto along = std::clamp(Physics::projectOnto(shape, tip), 0.f, 1.f);
            deepest =
                std::max(deepest, shape.radius - length(tip - shape.at(along)));
        }
    }
    return deepest;
}

// How much further apart or closer together than at rest neighbouring tips are.
float largestSpread(const Pose& pose)
{
    auto rest = tipsIn(restPose(hairy()));
    auto tips = tipsIn(pose);
    auto largest = 0.f;
    for (int i = 1; i < hairChainCount; ++i)
    {
        auto before = length(rest[i] - rest[i - 1]);
        auto now = length(tips[i] - tips[i - 1]);
        largest = std::max(largest, std::abs(now - before));
    }
    return largest;
}

bool hasFiniteTurns(const Pose& pose)
{
    return std::all_of(pose.locals.begin(),
                       pose.locals.end(),
                       [](const TRS& local)
                       {
                           const auto& turn = local.rotation;
                           return std::isfinite(turn.x) && std::isfinite(turn.y)
                                  && std::isfinite(turn.z) && std::isfinite(turn.w);
                       });
}

bool staysWithinLimits(const Pose& pose)
{
    // For what pushes the hair aside.
    constexpr auto slack = 6.f;
    auto settings = HairSwingSettings {};
    return hasFiniteTurns(pose)
           && largestBend(pose, 0) < settings.rootDegrees + slack
           && largestBend(pose, 1) < settings.bendDegrees + slack
           && largestBend(pose, 2) < settings.bendDegrees + slack;
}

using HairFrame =
    std::function<void(float time, const Pose& stiff, const Pose& loose)>;

// Hangs still first, then turns the head.
void turnHead(HairSwing& hair,
              float framesPerSecond,
              float seconds,
              const HairFrame& onFrame)
{
    hair.advance(0.f, restPose(hairy()));
    hair.advance(0.1f, restPose(hairy()));
    auto frames = static_cast<int>(std::lround(seconds * framesPerSecond));

    for (int i = 1; i <= frames; ++i)
    {
        auto time = static_cast<float>(i) / framesPerSecond;
        auto pose = withHeadTurned(headTurnAt(time));
        hair.advance(1.f / framesPerSecond, pose);
        onFrame(time, pose, swung(hair, pose));
    }
}
} // namespace

auto tHairRests = test("HairSwing/keepsItsGroomedShapeAtRest") = []
{
    auto hair = HairSwing {hairy()};
    check(hair.hasHair());
    auto rest = restPose(hairy());

    for (int i = 0; i < 60; ++i)
    {
        hair.advance(1.f / 60.f, rest);
        auto pose = swung(hair, rest);
        for (int joint = 0; joint < hairJointCount; ++joint)
            check(largestBend(pose, joint) < 0.5f);
    }
};

auto tHairLags = test("HairSwing/tipsLagBehindATurnOfTheHead") = []
{
    auto hair = HairSwing {hairy()};
    auto furthestBehind = 0.f;
    auto root = 0.f;
    auto tip = 0.f;

    turnHead(
        hair,
        60.f,
        turnSeconds * 0.5f,
        [&](float, const Pose& stiff, const Pose& loose)
        {
            // At the back of the head, which a turn to the left takes right.
            auto behind = tipsIn(loose)[4] - tipsIn(stiff)[4];
            auto way = cross(Vec3 {0.f, 1.f, 0.f},
                             tipsIn(stiff)[4] - Vec3 {0.f, 1.5f, 0.045f});
            furthestBehind = std::max(furthestBehind, -dot(behind, normalize(way)));

            auto rootNode = hairyNode(hairName(4, 1));
            auto tipNode = hairyNode(tipName(4));
            auto from = worldMatrices(hairy(), stiff);
            auto to = worldMatrices(hairy(), loose);
            auto moved = [&](int node)
            {
                return length(to[node].column(3).xyz() - from[node].column(3).xyz());
            };
            root = std::max(root, moved(rootNode));
            tip = std::max(tip, moved(tipNode));
        });

    check(furthestBehind > 0.008f);
    check(furthestBehind < 0.06f);
    check(tip > 3.f * root);
};

auto tHairSettles = test("HairSwing/settlesWithinASecondOfATurn") = []
{
    auto hair = HairSwing {hairy()};
    auto lastFrame = Pose {};

    turnHead(hair,
             60.f,
             turnSeconds + 1.5f,
             [&](float time, const Pose& stiff, const Pose& loose)
             {
                 if (time > turnSeconds + 1.f)
                 {
                     check(largestTipSwing(stiff, loose) < 0.001f);
                     check(largestTipSwing(lastFrame, loose) < 0.0002f);
                 }
                 lastFrame = loose;
             });
};

auto tHairCollides = test("HairSwing/tipsStayOutOfTheHeadAndTheNeck") = []
{
    auto hair = HairSwing {hairy()};
    auto deepest = -1.f;

    for (int i = 0; i < 150; ++i)
    {
        auto time = static_cast<float>(i) / 60.f;
        auto pose = withHeadTurned(50.f * std::sin(time * 9.f));
        PoseShaper {hairy(), pose}.turn(
            hairyNode("neck_01"),
            Quat::fromAxisAngle({1.f, 0.f, 0.f}, 0.35f * std::sin(time * 7.f)));
        hair.advance(1.f / 60.f, pose);
        deepest = std::max(deepest, deepestInShapes(hair, swung(hair, pose)));
    }

    check(hair.getShapes().size() == 4);
    check(deepest < 0.002f);
};

auto tHairFrameRate = test("HairSwingTiming/swingsAlikeAt30And120Frames") = []
{
    constexpr auto frames = 36;
    auto poses = Vector<Pose> {};
    auto slow = HairSwing {hairy()};
    auto fast = HairSwing {hairy()};

    turnHead(slow,
             30.f,
             frames / 30.f,
             [&](float, const Pose&, const Pose& loose) { poses.add(loose); });

    auto frame = 0;
    auto apart = 0.f;
    turnHead(fast,
             120.f,
             frames / 30.f,
             [&](float, const Pose&, const Pose& loose)
             {
                 if (++frame % 4 == 0)
                     apart = std::max(apart,
                                      largestTipSwing(poses[frame / 4 - 1], loose));
             });

    check(frame == frames * 4);
    check(apart < 0.004f, std::to_string(apart));
};

auto tHairAnyRate = test("HairSwingTiming/isSteadyFrom15To240Frames") = []
{
    for (auto rate: {15.f, 50.f, 240.f})
    {
        auto hair = HairSwing {hairy()};
        turnHead(hair,
                 rate,
                 turnSeconds + 1.1f,
                 [&](float time, const Pose& stiff, const Pose& loose)
                 {
                     check(staysWithinLimits(loose));
                     if (time > turnSeconds + 1.f)
                         check(largestTipSwing(stiff, loose) < 0.001f);
                 });
    }
};

auto tHairOddFrames = test("HairSwingTiming/oneLongOrTinyFrameDoesNotThrowIt") = []
{
    for (auto odd: {0.5f, 5.f, 1e-5f, 0.f})
    {
        auto hair = HairSwing {hairy()};
        for (int i = 0; i < 10; ++i)
            hair.advance(1.f / 60.f, restPose(hairy()));

        auto pose = withHeadTurned(turnDegrees);
        auto placement = Mat4::translation({0.f, 0.f, 0.7f});
        hair.advance(odd, pose, placement);
        auto first = swung(hair, pose);
        check(staysWithinLimits(first));
        check(largestTipSwing(pose, first) < 0.03f);

        for (int i = 0; i < 70; ++i)
        {
            hair.advance(i % 2 == 0 ? 0.03f : 1e-5f, pose, placement);
            check(staysWithinLimits(swung(hair, pose)));
        }

        check(largestTipSwing(pose, swung(hair, pose)) < 0.001f);
    }
};

auto tHairTeleport = test("HairSwing/hangsStillAfterAResetElsewhere") = []
{
    auto hair = HairSwing {hairy()};
    turnHead(hair, 60.f, 0.2f, [](float, const Pose&, const Pose&) {});

    auto pose = restPose(hairy());
    auto placement = Mat4::translation({30.f, 2.f, -12.f}) * Mat4::rotationY(2.5f);
    hair.reset();
    check(hasSameTurns(swung(hair, pose), pose));

    for (int i = 0; i < 60; ++i)
    {
        hair.advance(1.f / 60.f, pose, placement);
        check(largestTipSwing(pose, swung(hair, pose)) < 0.001f);
    }
};

auto tHairJump = test("HairSwing/goesAlongWithAJumpThatNobodyAnnounced") = []
{
    auto hair = HairSwing {hairy()};
    auto pose = restPose(hairy());
    hair.advance(1.f / 60.f, pose);
    hair.advance(1.f / 60.f, pose);

    for (int i = 0; i < 30; ++i)
    {
        hair.advance(1.f / 60.f, pose, Mat4::translation({3.f, 0.f, 4.f}));
        check(largestTipSwing(pose, swung(hair, pose)) < 0.001f);
    }
};

auto tHairMovingCut = test("HairSwing/cutToAWalkDoesNotThrowIt") = []
{
    auto hair = HairSwing {hairy()};
    auto pose = restPose(hairy());

    for (int i = 0; i < 60; ++i)
    {
        auto walked = 1.4f * static_cast<float>(i) / 60.f;
        hair.advance(1.f / 60.f, pose, Mat4::translation({0.f, 0.f, walked}));
        auto swing = largestTipSwing(pose, swung(hair, pose));
        check(swing < 0.004f, std::to_string(swing));
    }
};

auto tHairAmount = test("HairSwing/amountFadesItOut") = []
{
    auto swingFor = [](float amount)
    {
        auto hair = HairSwing {hairy()};
        hair.setAmount(amount);
        auto largest = 0.f;
        turnHead(hair,
                 60.f,
                 turnSeconds,
                 [&](float, const Pose& stiff, const Pose& loose)
                 {
                     largest = std::max(largest, largestTipSwing(stiff, loose));
                     check(amount > 0.f || hasSameTurns(stiff, loose));
                 });
        return largest;
    };

    auto half = swingFor(0.5f) / swingFor(1.f);
    check(half > 0.4f && half < 0.6f);
    check(swingFor(0.f) == 0.f);
};

auto tHairMissing = test("HairSwing/leavesAModelWithoutHairAlone") = []
{
    auto model = hairyModel(false);
    auto hair = HairSwing {model};
    check(!hair.hasHair());

    auto pose = restPose(model);
    hair.advance(1.f / 60.f, pose);
    hair.reset();
    check(hasSameTurns(swung(hair, pose), pose));
    check(hair.getShapes().empty());

    auto lacking = HairSwing {hairy(), {.chains = {{"hair_01_01", "nothing"}}}};
    check(!lacking.hasHair());

    auto empty = Model {};
    check(!HairSwing {empty}.hasHair());
};

auto tHairTogether = test("HairSwing/neighboursStaySideBySide") = []
{
    auto hair = HairSwing {hairy()};
    auto spread = 0.f;
    turnHead(hair,
             60.f,
             1.5f,
             [&](float, const Pose&, const Pose& loose)
             { spread = std::max(spread, largestSpread(loose)); });

    check(spread < 0.01f);
};

auto tHairGiven = test("HairSwing/swingsOnlyTheChainsItIsGiven") = []
{
    auto hair = HairSwing {hairy(),
                           {.chains = {{"hair_02_01", "hair_02_02", "hair_02_03"}}}};
    auto given = 0.f;
    auto other = 0.f;

    turnHead(hair,
             60.f,
             turnSeconds,
             [&](float, const Pose& stiff, const Pose& loose)
             {
                 auto from = tipsIn(stiff);
                 auto to = tipsIn(loose);
                 given = std::max(given, length(to[1] - from[1]));
                 other = std::max(other, length(to[2] - from[2]));
             });

    check(given > 0.005f);
    check(other == 0.f);
};

auto tHairPerformer = test("HairSwing/performerSwingsItLast") = []
{
    auto swingWith = [](float amount)
    {
        auto performer = HumanPerformer {hairy(), hairy()};
        performer.setHairAmount(amount);
        performer.lookAt({5.f, 1.5f, 0.f});
        auto largest = 0.f;

        for (int i = 0; i < 60; ++i)
        {
            performer.advance(1.f / 60.f);
            largest = std::max(largest, largestBend(performer.getPose(), 2));
        }

        auto settled = performer.getPose();
        performer.placeAt({.position = {9.f, 0.f, 9.f}});
        check(largestTipSwing(settled, performer.getPose()) < 0.003f);
        return largest;
    };

    check(swingWith(1.f) > 0.5f);
    check(swingWith(0.f) < 0.05f);
};
