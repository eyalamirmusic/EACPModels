#include "RagdollTestHelpers.h"

#include <EACPModels/Animation/BoneTurns.h>
#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

using namespace nano;
using namespace EACPModels;

namespace
{
using RagdollTestHelpers::fighterModel;
using RagdollTestHelpers::fighterMove;

constexpr auto idleFrame = 1.f / 60.f;

const BodyRig& idleRig()
{
    static const auto rig = makeBodyRig(fighterModel());
    return rig;
}

Vec3 idlePlaceOf(const Pose& pose, BodyJoint joint, const Vec3& offset = {})
{
    auto shaped = pose;
    auto shaper = PoseShaper {fighterModel(), shaped};
    auto node = idleRig().nodeOf(joint);
    auto turn = shaper.rotationOf(node) * idleRig().rotationOf(joint).inverse();
    return shaper.positionOf(node) + turn * offset;
}

Quat idleRotationOf(const Pose& pose, BodyJoint joint)
{
    auto shaped = pose;
    return PoseShaper {fighterModel(), shaped}.rotationOf(idleRig().nodeOf(joint));
}

Vec3 breastboneOf(const Pose& pose)
{
    return idlePlaceOf(pose, BodyJoint::UpperSpine, {0.f, 0.05f, 0.15f});
}

Pose livened(const IdleLife& life, const Pose& incoming)
{
    auto pose = incoming;
    life.applyTo(pose);
    return pose;
}

void advanceFor(IdleLife& life, float seconds, float framesPerSecond)
{
    auto frames = static_cast<int>(std::lround(seconds * framesPerSecond));
    for (int i = 0; i < frames; ++i)
        life.advance(1.f / framesPerSecond);
}

bool isSamePose(const Pose& a, const Pose& b)
{
    for (int i = 0; i < a.locals.size(); ++i)
    {
        auto& one = a.locals[i];
        auto& other = b.locals[i];

        if (one.translation != other.translation || one.rotation != other.rotation
            || one.scale != other.scale)
            return false;
    }

    return a.locals.size() == b.locals.size();
}

float furthestApart(const Pose& a, const Pose& b)
{
    auto furthest = 0.f;
    for (auto joint: bodyJoints())
    {
        if (idleRig().has(joint))
            furthest = std::max(
                furthest, length(idlePlaceOf(a, joint) - idlePlaceOf(b, joint)));
    }

    return furthest;
}

float sidewaysShift(const IdleLife& life)
{
    auto rest = restPose(fighterModel());
    return idlePlaceOf(livened(life, rest), BodyJoint::Pelvis).x
           - idlePlaceOf(rest, BodyJoint::Pelvis).x;
}

Vector<float> sidewaysShifts(IdleLife& life, int seconds)
{
    auto shifts = Vector<float> {};
    for (int i = 0; i < seconds * 2; ++i)
    {
        life.advance(0.5f);
        shifts.add(sidewaysShift(life));
    }

    return shifts;
}

Model withoutJoints(std::initializer_list<BodyJoint> missing)
{
    auto model = fighterModel();
    for (auto joint: missing)
        model.nodes[idleRig().nodeOf(joint)].name = "other";
    return model;
}

bool isFinite(const Pose& pose)
{
    return std::ranges::all_of(pose.locals,
                               [](const TRS& local)
                               {
                                   return std::isfinite(length(local.translation))
                                          && std::isfinite(local.rotation.w)
                                          && std::isfinite(
                                              length(local.rotation.xyz()))
                                          && std::isfinite(length(local.scale));
                               });
}

auto tIdleAmount = test("IdleLife/noAmountLeavesThePoseExactly") = []
{
    auto life = IdleLife {fighterModel()};
    auto incoming = fighterMove(1.f);
    life.advance(3.f);

    check(!isSamePose(livened(life, incoming), incoming));
    life.setAmount(0.f);
    check(isSamePose(livened(life, incoming), incoming));
};

auto tIdleFadesIn = test("IdleLife/aSmallAmountChangesThePoseLittle") = []
{
    auto life = IdleLife {fighterModel()};
    life.setAmount(0.001f);

    for (auto& incoming: {restPose(fighterModel()), fighterMove(1.f)})
    {
        for (int i = 0; i < 40; ++i)
        {
            life.advance(0.7f);
            check(furthestApart(livened(life, incoming), incoming) < 0.002f);
        }
    }
};

auto tIdleFeet = test("IdleLife/feetStayInPlace") = []
{
    using enum BodyJoint;

    auto life = IdleLife {fighterModel()};
    life.breathe(35.f, 2.5f);

    for (auto& incoming:
         {restPose(fighterModel()), fighterMove(0.5f), fighterMove(2.f)})
    {
        auto moved = 0.f;
        auto turned = 0.f;
        auto shifted = 0.f;

        for (int i = 0; i < 200; ++i)
        {
            life.advance(0.37f);
            auto pose = livened(life, incoming);
            shifted = std::max(
                shifted,
                length(idlePlaceOf(pose, Pelvis) - idlePlaceOf(incoming, Pelvis)));

            for (auto joint: {LeftFoot, RightFoot, LeftBall, RightBall})
                moved = std::max(
                    moved,
                    length(idlePlaceOf(pose, joint) - idlePlaceOf(incoming, joint)));

            for (auto joint: {LeftFoot, RightFoot})
                turned = std::max(turned,
                                  length(Physics::rotationBetween(
                                      idleRotationOf(pose, joint),
                                      idleRotationOf(incoming, joint))));
        }

        check(moved < 0.001f, std::to_string(moved));
        check(turned < 0.002f, std::to_string(turned));
        check(shifted > 0.012f, std::to_string(shifted));
    }
};

auto tIdleHead = test("IdleLife/breathingMovesTheChestAndHardlyTheHead") = []
{
    using enum BodyJoint;

    auto life = IdleLife {fighterModel()};
    auto incoming = restPose(fighterModel());
    life.setWeightShift(0.f);

    auto chest = 0.f;
    auto chestRise = 0.f;
    auto shoulder = 0.f;
    auto head = 0.f;

    for (int i = 0; i < 300; ++i)
    {
        life.advance(idleFrame);
        auto pose = livened(life, incoming);
        auto chestMove = breastboneOf(pose) - breastboneOf(incoming);
        auto armMove =
            idlePlaceOf(pose, LeftUpperArm) - idlePlaceOf(incoming, LeftUpperArm);

        chest = std::max(chest, length(chestMove));
        chestRise = std::max(chestRise, chestMove.y);
        shoulder = std::max(shoulder, armMove.y);
        head = std::max(
            head, length(idlePlaceOf(pose, Head) - idlePlaceOf(incoming, Head)));
    }

    check(chest > 0.003f, std::to_string(chest));
    check(chestRise > 0.001f, std::to_string(chestRise));
    check(shoulder > 0.002f, std::to_string(shoulder));
    check(head < 0.2f * chest, std::to_string(head));
};

auto tIdleBreathShape = test("IdleLife/breathesInFasterThanOutAndRests") = []
{
    auto life = IdleLife {fighterModel()};
    auto in = 0;
    auto out = 0;
    auto resting = 0;
    auto before = life.getBreath();

    for (int i = 0; i < 60 * 60; ++i)
    {
        life.advance(idleFrame);
        auto breath = life.getBreath();
        in += breath > before ? 1 : 0;
        out += breath < before ? 1 : 0;
        resting += breath == before ? 1 : 0;
        before = breath;
    }

    check(in < out);
    check(resting > 200);
    check(resting < in);
};

auto tIdleSeeds = test("IdleLife/theSeedDecidesTheMotion") = []
{
    auto incoming = fighterMove(1.f);
    auto one = IdleLife {fighterModel(), {}, 7};
    auto same = IdleLife {fighterModel(), {}, 7};
    auto other = IdleLife {fighterModel(), {}, 8};
    auto furthest = 0.f;

    for (int i = 0; i < 100; ++i)
    {
        for (auto* life: {&one, &same, &other})
            life->advance(0.3f);

        auto pose = livened(one, incoming);
        check(isSamePose(pose, livened(same, incoming)));
        furthest = std::max(furthest, furthestApart(pose, livened(other, incoming)));
    }

    check(furthest > 0.01f);
};

auto tIdleFrameRate = test("IdleLife/theFrameRateDoesNotMatter") = []
{
    auto incoming = fighterMove(1.f);
    auto slow = IdleLife {fighterModel(), {}, 3};
    auto fast = IdleLife {fighterModel(), {}, 3};

    for (int i = 0; i < 60; ++i)
    {
        if (i == 20)
        {
            slow.breathe(35.f, 2.5f);
            fast.breathe(35.f, 2.5f);
        }

        advanceFor(slow, 2.f, 30.f);
        advanceFor(fast, 2.f, 120.f);

        auto apart = furthestApart(livened(slow, incoming), livened(fast, incoming));
        check(apart < 1e-4f, std::to_string(apart));
    }
};

auto tIdleRate = test("IdleLife/aNewRateIsEasedInto") = []
{
    auto incoming = restPose(fighterModel());
    auto life = IdleLife {fighterModel()};
    life.setWeightShift(0.f);

    auto before = livened(life, incoming);
    auto largestStep = 0.f;
    auto largestBreath = 0.f;

    for (int i = 0; i < 60 * 30; ++i)
    {
        if (i % 300 == 150)
            life.breathe(i % 600 < 300 ? 40.f : 10.f, i % 600 < 300 ? 2.5f : 1.f);

        auto breath = life.getBreath();
        life.advance(idleFrame);
        largestBreath = std::max(largestBreath, std::abs(life.getBreath() - breath));

        auto pose = livened(life, incoming);
        largestStep =
            std::max(largestStep, length(breastboneOf(pose) - breastboneOf(before)));
        before = pose;
    }

    check(largestBreath < 0.06f, std::to_string(largestBreath));
    check(largestStep < 0.0015f, std::to_string(largestStep));

    life.breathe(30.f, 2.f);
    advanceFor(life, 15.f, 60.f);
    check(std::abs(life.getBreathsPerMinute() - 30.f) < 0.1f);
    check(std::abs(life.getBreathDepth() - 2.f) < 0.01f);
};

auto tIdleNoLoop = test("IdleLife/theWeightShiftDoesNotRepeat") = []
{
    auto life = IdleLife {fighterModel()};
    life.breathe(0.f, 0.f);
    auto shifts = sidewaysShifts(life, 300);

    check(std::ranges::max(shifts) > 0.01f);
    check(std::ranges::min(shifts) < -0.01f);

    constexpr auto shortestLoop = 20;
    constexpr auto compared = 120;
    auto closest = 1.f;

    for (int lag = shortestLoop; lag + compared <= shifts.size(); ++lag)
    {
        auto difference = 0.f;
        for (int i = 0; i < compared; ++i)
            difference += std::abs(shifts[i] - shifts[i + lag]);
        closest = std::min(closest, difference / compared);
    }

    check(closest > 0.003f, std::to_string(closest));
};

auto tIdleSmooth = test("IdleLife/theWeightShiftsWithoutAJump") = []
{
    auto life = IdleLife {fighterModel()};
    auto before = sidewaysShift(life);
    auto largestStep = 0.f;

    for (int i = 0; i < 60 * 40; ++i)
    {
        life.advance(idleFrame);
        auto now = sidewaysShift(life);
        largestStep = std::max(largestStep, std::abs(now - before));
        before = now;
    }

    check(largestStep < 0.001f, std::to_string(largestStep));
};

auto tIdleMissing = test("IdleLife/missingJointsAreLeftOut") = []
{
    using enum BodyJoint;

    auto incoming = fighterMove(1.f);

    for (auto& model: {withoutJoints({Neck}),
                       withoutJoints({Head, LeftClavicle}),
                       withoutJoints({UpperSpine}),
                       withoutJoints({LowerSpine, MiddleSpine, UpperSpine}),
                       withoutJoints({MiddleSpine, UpperSpine, RightUpperArm}),
                       withoutJoints({LeftBall, RightBall}),
                       withoutJoints({Pelvis}),
                       withoutJoints({RightCalf})})
    {
        auto life = IdleLife {model};
        life.advance(2.f);
        auto pose = livened(life, incoming);
        check(isFinite(pose));

        for (auto joint: {LeftFoot, RightFoot})
            check(length(idlePlaceOf(pose, joint) - idlePlaceOf(incoming, joint))
                  < 0.001f);
    }

    auto empty = Model {};
    auto nobody = IdleLife {empty};
    auto none = Pose {};
    nobody.advance(1.f);
    nobody.applyTo(none);
    check(none.locals.empty());
};
} // namespace
