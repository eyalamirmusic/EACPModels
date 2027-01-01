#include "TestHelpers.h"

#include <EACPModels/Animation/BoneTurns.h>
#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto transitionFrame = 1.f / 240.f;
constexpr auto transitionAxis = Vec3 {0.f, 0.f, 1.f};

Pose jointPose(const Vec3& position,
               float angle,
               const Vec3& scale = {1.f, 1.f, 1.f},
               float weight = 0.f)
{
    auto pose = Pose {};
    pose.locals.add(
        TRS {position, Quat::fromAxisAngle(transitionAxis, angle), scale});
    pose.weights.add(Vector<float> {weight});
    return pose;
}

// Moves at 2 units, turns at 3 radians, grows by 0.5 and morphs by 0.8 a second.
Pose swingingPose(float time)
{
    auto size = 1.f + 0.5f * time;
    return jointPose(
        {2.f * time, 0.f, 0.f}, 3.f * time, {size, size, size}, 0.8f * time);
}

Pose stillPose()
{
    return jointPose({0.f, 0.5f, 0.f}, -0.4f);
}

float angleBetween(const Pose& from, const Pose& to)
{
    return length(
        Physics::rotationBetween(from.locals[0].rotation, to.locals[0].rotation));
}

float turnSpeed(const Pose& from, const Pose& to)
{
    return Physics::rotationBetween(from.locals[0].rotation, to.locals[0].rotation).z
           / transitionFrame;
}

Vec3 moveSpeed(const Pose& from, const Pose& to)
{
    return (to.locals[0].translation - from.locals[0].translation)
           * (1.f / transitionFrame);
}

float scaleSpeed(const Pose& from, const Pose& to)
{
    return (to.locals[0].scale.x - from.locals[0].scale.x) / transitionFrame;
}

float weightSpeed(const Pose& from, const Pose& to)
{
    return (to.weights[0][0] - from.weights[0][0]) / transitionFrame;
}

bool samePose(const Pose& a, const Pose& b, float allowed = 1e-5f)
{
    return near(a.locals[0].translation, b.locals[0].translation, allowed)
           && near(a.locals[0].scale, b.locals[0].scale, allowed)
           && angleBetween(a, b) <= allowed
           && near(a.weights[0][0], b.weights[0][0], allowed);
}

bool exactlySame(const TRS& a, const TRS& b)
{
    return a.translation == b.translation && a.rotation == b.rotation
           && a.scale == b.scale;
}

bool isFinitePose(const Pose& pose)
{
    const auto& local = pose.locals[0];
    return std::isfinite(length(local.translation))
           && std::isfinite(length(local.scale))
           && std::isfinite(length(local.rotation.xyz()))
           && std::isfinite(local.rotation.w) && std::isfinite(pose.weights[0][0]);
}

Pose playSwing(PoseTransition& transition, int frames = 48)
{
    for (int i = 0; i <= frames; ++i)
        transition.apply(swingingPose((float) i * transitionFrame), transitionFrame);

    return transition.getPose();
}
} // namespace

auto tTransitionPassesThrough =
    test("PoseTransition/showsPosesAsTheyComeBefore") = []
{
    auto transition = PoseTransition {};
    check(!transition.isActive());
    const auto& pose = transition.apply(stillPose(), 0.f);
    check(exactlySame(pose.locals[0], stillPose().locals[0]));
    check(near(transition.getAmount(), 1.f));
};

auto tTransitionStartsOutgoing = test("PoseTransition/startsAtTheOutgoingPose") = []
{
    auto transition = PoseTransition {};
    auto outgoing = playSwing(transition);
    transition.start(0.3f);
    check(transition.isActive());
    check(samePose(transition.apply(stillPose(), 0.f), outgoing));
};

auto tTransitionKeepsSpeed = test("PoseTransition/keepsItsSpeedAcrossTheSwitch") = []
{
    auto transition = PoseTransition {};
    auto outgoing = playSwing(transition);
    transition.start(0.3f);
    auto next = transition.apply(stillPose(), transitionFrame);

    // Within a tenth of each speed.
    check(near(moveSpeed(outgoing, next), {2.f, 0.f, 0.f}, 0.15f));
    check(near(turnSpeed(outgoing, next), 3.f, 0.25f));
    check(near(scaleSpeed(outgoing, next), 0.5f, 0.05f));
    check(near(weightSpeed(outgoing, next), 0.8f, 0.05f));
};

auto tCrossfadeLosesSpeed = test("PoseTransition/aFadeFromAStillPoseStops") = []
{
    auto transition = PoseTransition {};
    auto outgoing = playSwing(transition);
    auto amount = easedThrough(transitionFrame / 0.3f);
    auto next = blendPoses(outgoing, stillPose(), amount);

    check(length(moveSpeed(outgoing, next) - Vec3 {2.f, 0.f, 0.f}) > 1.5f);
    check(std::abs(turnSpeed(outgoing, next) - 3.f) > 2.5f);
};

auto tTransitionNeverJerks =
    test("PoseTransition/changesSpeedGraduallyThroughout") = []
{
    auto transition = PoseTransition {};
    auto previous = playSwing(transition);
    auto speed = 3.f;
    auto largestChange = 0.f;
    transition.start(0.3f);

    for (int i = 0; i < 100; ++i)
    {
        auto next = transition.apply(stillPose(), transitionFrame);
        auto nextSpeed = turnSpeed(previous, next);
        largestChange = std::max(largestChange, std::abs(nextSpeed - speed));
        speed = nextSpeed;
        previous = next;
    }

    check(largestChange < 0.4f);
};

auto tTransitionArrives = test("PoseTransition/endsAtExactlyTheIncomingPose") = []
{
    auto transition = PoseTransition {};
    playSwing(transition);
    transition.start(0.3f);
    transition.apply(stillPose(), 0.29f);
    check(transition.isActive());

    auto last = transition.apply(stillPose(), 0.02f);
    check(!transition.isActive());
    check(exactlySame(last.locals[0], stillPose().locals[0]));
    check(last.weights[0][0] == stillPose().weights[0][0]);
};

auto tTransitionRestarts = test("PoseTransition/carriesOnWhenSwitchedHalfway") = []
{
    auto transition = PoseTransition {};
    playSwing(transition);
    transition.start(0.3f);

    for (int i = 0; i < 29; ++i)
        transition.apply(stillPose(), transitionFrame);

    auto before = transition.getPose();
    auto halfway = transition.apply(stillPose(), transitionFrame);
    auto other = jointPose({-1.f, 0.f, 1.f}, 1.5f);
    transition.start(0.3f);
    check(samePose(transition.apply(other, 0.f), halfway));

    auto after = transition.apply(other, transitionFrame);
    check(near(moveSpeed(halfway, after), moveSpeed(before, halfway), 0.3f));
    check(near(turnSpeed(halfway, after), turnSpeed(before, halfway), 0.4f));
};

auto tTransitionShortWay =
    test("PoseTransition/takesTheShortWayToANegatedRotation") = []
{
    auto transition = PoseTransition {};
    auto outgoing = jointPose({}, 0.2f);
    auto incoming = jointPose({}, 0.5f);
    auto& turned = incoming.locals[0].rotation;
    turned = {-turned.x, -turned.y, -turned.z, -turned.w};

    transition.apply(outgoing, transitionFrame);
    transition.apply(outgoing, transitionFrame);
    transition.start(0.3f);

    for (int i = 0; i < 80; ++i)
    {
        const auto& pose = transition.apply(incoming, transitionFrame);
        check(angleBetween(outgoing, pose) <= 0.301f);
        check(angleBetween(pose, incoming) <= 0.301f);
    }
};

auto tTransitionKeepsSide = test("PoseTransition/keepsItsWayRoundPastAHalfTurn") = []
{
    constexpr auto pi = std::numbers::pi_v<float>;
    auto transition = PoseTransition {};
    transition.apply(jointPose({}, 0.f), transitionFrame);
    transition.apply(jointPose({}, 0.f), transitionFrame);
    transition.start(0.5f);
    auto previous = transition.getPose();

    for (int i = 1; i < 120; ++i)
    {
        auto angle = pi - 0.3f + 1.2f * (float) i * transitionFrame;
        auto next = transition.apply(jointPose({}, angle), transitionFrame);
        check(angleBetween(previous, next) < 0.06f);
        previous = next;
    }
};

auto tTransitionHalfTurn =
    test("PoseTransition/staysSmoothWhereAFadeChangesItsWayRound") = []
{
    constexpr auto pi = std::numbers::pi_v<float>;
    constexpr auto seconds = 0.8f;
    auto lying = jointPose({}, 0.f);
    auto transition = PoseTransition {};
    transition.apply(lying, transitionFrame);
    transition.start(seconds);

    auto faded = lying;
    auto shown = lying;
    auto largestFadedTurn = 0.f;
    auto largestTurn = 0.f;

    for (int i = 1; i <= 240; ++i)
    {
        auto time = (float) i * transitionFrame;
        auto take = jointPose({}, pi - 0.05f + 0.125f * time);
        auto amount = easedThrough(std::min(time / seconds, 1.f));
        auto nextFaded = blendPoses(lying, take, amount);
        auto next = transition.apply(take, transitionFrame);
        largestFadedTurn =
            std::max(largestFadedTurn, angleBetween(faded, nextFaded));
        largestTurn = std::max(largestTurn, angleBetween(shown, next));
        faded = nextFaded;
        shown = next;
    }

    check(largestFadedTurn > 1.f);
    check(largestTurn < 0.04f);
    check(angleBetween(shown, jointPose({}, pi + 0.075f)) < 1e-3f);
};

auto tTransitionZeroStep = test("PoseTransition/staysFiniteWithoutTimePassing") = []
{
    auto transition = PoseTransition {};
    transition.start(0.3f);
    check(!transition.isActive());

    for (auto step: {0.f, 1e-9f, 0.f, -1.f})
    {
        check(isFinitePose(transition.apply(swingingPose(0.1f), step)));
        transition.start(0.3f);
        check(isFinitePose(transition.apply(stillPose(), step)));
    }

    transition.start(0.f);
    check(samePose(transition.apply(stillPose(), 0.f), stillPose()));
};

auto tTransitionPausedKeepsSpeed =
    test("PoseTransition/keepsItsSpeedOverAnEmptyFrame") = []
{
    auto transition = PoseTransition {};
    auto outgoing = playSwing(transition);
    transition.apply(outgoing, 0.f);
    transition.start(0.3f);
    auto next = transition.apply(stillPose(), transitionFrame);
    check(near(turnSpeed(outgoing, next), 3.f, 0.25f));
};

auto tTransitionScale = test("PoseTransition/neverTurnsAShrinkingNodeInsideOut") = []
{
    auto transition = PoseTransition {};
    transition.apply(jointPose({}, 0.f, {1.f, 1.f, 1.f}), transitionFrame);
    transition.apply(jointPose({}, 0.f, {0.5f, 0.5f, 0.5f}), transitionFrame);
    transition.start(0.3f);

    for (int i = 0; i < 80; ++i)
        check(transition.apply(stillPose(), transitionFrame).locals[0].scale.x
              > 0.f);
};

auto tTransitionOtherNodes =
    test("PoseTransition/showsNodesItHasNotSeenAsTheyCome") = []
{
    auto transition = PoseTransition {};
    playSwing(transition);
    transition.start(0.3f);

    auto larger = stillPose();
    larger.locals.add(TRS {{1.f, 2.f, 3.f}});
    larger.weights.add(Vector<float> {0.25f, 0.5f});
    const auto& pose = transition.apply(larger, transitionFrame);
    check(pose.locals.size() == 2);
    check(exactlySame(pose.locals[1], larger.locals[1]));
    check(near(pose.weights[1][1], 0.5f));
    check(isFinitePose(transition.apply(stillPose(), transitionFrame)));
};
