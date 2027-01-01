#include "TestHelpers.h"

#include <numbers>

using namespace nano;
using namespace EACPModels;
using Physics::RoundedSegment;
using TestHelpers::near;

namespace
{
constexpr auto seamRightAngle = std::numbers::pi_v<float> * 0.5f;

RoundedSegment ballAt(const Vec3& place, float radius = 0.1f)
{
    return {place, place, radius};
}

RoundedSegment uprightAt(float x, float radius = 0.1f)
{
    return {{x, 0.f, 0.f}, {x, 1.f, 0.f}, radius};
}

// A hip, a knee and an ankle, half a metre apart, straight down.
Model hangingLeg()
{
    auto model = Model {};

    for (int i = 0; i < 3; ++i)
    {
        auto node = Node {};
        node.parent = i - 1;
        node.local.translation = {0.f, i == 0 ? 1.f : -0.5f, 0.f};

        if (i < 2)
            node.children.add(i + 1);

        model.nodes.add(node);
    }

    return model;
}

Quat bentBy(float radians)
{
    return Quat::fromAxisAngle({1.f, 0.f, 0.f}, radians);
}
} // namespace

auto tBodyApart = test("BodyOverlap/apartIsBelowZeroByTheGap") = []
{ check(near(overlapDepth(uprightAt(0.f), uprightAt(0.5f)), -0.3f)); };

auto tBodyOverlapping = test("BodyOverlap/tellsTheDepthAndTheParts") = []
{
    auto body = Vector<RoundedSegment> {uprightAt(-2.f), uprightAt(0.f)};
    auto other =
        Vector<RoundedSegment> {uprightAt(5.f), uprightAt(0.18f), uprightAt(0.15f)};
    auto found = deepestOverlap(body, other);

    check(found.has_value());
    check(found->part == 1);
    check(found->otherPart == 2);
    check(near(found->depth, 0.05f));
};

auto tBodyCrossing = test("BodyOverlap/crossingPartsAreAsDeepAsBothAreThick") = []
{
    auto lying = RoundedSegment {{-0.3f, 0.47f, 0.f}, {0.9f, 0.47f, 0.f}, 0.05f};
    check(near(overlapDepth(uprightAt(0.f), lying), 0.15f));

    auto passing = RoundedSegment {{-0.3f, 0.47f, 0.2f}, {0.9f, 0.47f, 0.2f}, 0.05f};
    check(near(overlapDepth(uprightAt(0.f), passing), -0.05f));
};

auto tBodyZeroLength = test("BodyOverlap/partsWithoutLengthAreBalls") = []
{
    auto ball = ballAt({0.f, 1.25f, 0.f});
    check(near(overlapDepth(ball, uprightAt(0.f)), -0.05f));
    check(near(overlapDepth(uprightAt(0.f), ball), -0.05f));
    check(near(overlapDepth(ball, ballAt({0.15f, 1.25f, 0.f})), 0.05f));
    check(near(overlapDepth(ball, ball), 0.2f));
};

auto tBodyNoParts = test("BodyOverlap/noneWithoutParts") = []
{
    auto body = Vector<RoundedSegment> {uprightAt(0.f)};
    check(!deepestOverlap(body, {}));
    check(!deepestOverlap({}, body));
    check(!deepestOverlapWithin(body));
};

auto tBodyNeighbours = test("BodyOverlap/leavesOutPartsThatAlwaysTouch") = []
{
    auto body =
        Vector<RoundedSegment> {uprightAt(0.f), uprightAt(0.05f), uprightAt(0.2f)};

    auto all = deepestOverlapWithin(body);
    check(all && all->part == 0 && all->otherPart == 1);
    check(near(all->depth, 0.15f));

    auto touching = Vector<PartPair> {{1, 0}};
    auto rest = deepestOverlapWithin(body, touching);
    check(rest && rest->part == 1 && rest->otherPart == 2);
    check(near(rest->depth, 0.05f));

    touching.add({1, 2});
    touching.add({0, 2});
    check(!deepestOverlapWithin(body, touching));
};

auto tBodyWorst = test("BodyOverlap/worstKeepsItsTimeAndParts") = []
{
    auto worst = WorstOverlap {};
    worst.watch({}, 0.0);
    check(!worst.get());

    worst.watch(PartOverlap {0, 1, -0.2f}, 1.0);
    worst.watch(PartOverlap {2, 3, 0.04f}, 2.0);
    worst.watch(PartOverlap {4, 5, 0.04f}, 3.0);
    worst.watch(PartOverlap {6, 7, 0.01f}, 4.0);
    worst.watch({}, 5.0);

    check(worst.get().has_value());
    check(worst.get()->time == 2.0);
    check(worst.get()->overlap.part == 2);
    check(worst.get()->overlap.otherPart == 3);
    check(near(worst.get()->overlap.depth, 0.04f));
};

auto tBodyClearance = test("BodyClearance/tellsTheLowestPart") = []
{
    auto body = Vector<RoundedSegment> {ballAt({0.f, 1.f, 0.f}),
                                        {{0.f, 0.9f, 0.f}, {0.f, 0.3f, 0.f}, 0.1f}};
    auto lowest = lowestClearance(body);

    check(lowest.has_value());
    check(lowest->part == 1);
    check(near(lowest->height, 0.2f));
    check(!lowestClearance({}));
};

auto tBodyUnderGround = test("BodyClearance/underTheGroundIsBelowZero") = []
{
    check(near(clearanceOf(ballAt({0.f, 0.04f, 0.f})), -0.06f));

    auto raised = [](const Vec3&) { return 0.5f; };
    check(near(clearanceOf(ballAt({0.f, 0.4f, 0.f}), raised), -0.2f));
};

auto tBodyStep = test("BodyClearance/theHigherEndMayBeTheNearerOnAStep") = []
{
    auto step = [](const Vec3& place) { return place.x > 0.5f ? 0.3f : 0.f; };
    auto part = RoundedSegment {{0.f, 0.3f, 0.f}, {1.f, 0.35f, 0.f}, 0.1f};
    check(near(clearanceOf(part, step), -0.05f));
};

auto tBodyLargestMove = test("PoseSeam/largestMoveTellsWhichPlace") = []
{
    auto from = Vector<Vec3> {{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {2.f, 0.f, 0.f}};
    auto to = Vector<Vec3> {{0.f, 0.1f, 0.f}, {1.f, 0.f, 0.3f}, {2.f, 0.f, 0.f}};

    check(largestMove(from, to).index == 1);
    check(near(largestMove(from, to).distance, 0.3f));
    check(largestMove(from, from).index == -1);
};

auto tBodySeam = test("PoseSeam/tellsTheJointsThatTurnAndMoveMost") = []
{
    auto model = hangingLeg();
    auto before = restPose(model);
    auto after = before;
    after.locals[1].rotation = bentBy(seamRightAngle);
    auto seam = seamBetween(model, before, after);

    check(seam.turnedNode == 1);
    check(near(seam.angle, seamRightAngle));
    check(seam.movedNode == 2);
    check(near(seam.distance, 0.5f * std::numbers::sqrt2_v<float>));
};

auto tBodySeamOfNodes = test("PoseSeam/looksOnlyAtTheNodesGiven") = []
{
    auto model = hangingLeg();
    auto before = restPose(model);
    auto after = before;
    after.locals[0].translation.x += 0.02f;
    after.locals[1].rotation = bentBy(seamRightAngle);
    auto hip = Vector<int> {0};
    auto seam = seamBetween(model, before, after, hip);

    check(seam.movedNode == 0);
    check(near(seam.distance, 0.02f));
    check(seam.turnedNode == -1);
};

auto tBodySeamSigns = test("PoseSeam/oppositeQuaternionsAreNoTurn") = []
{
    auto model = hangingLeg();
    auto before = restPose(model);
    before.locals[1].rotation = bentBy(0.7f);
    auto after = before;
    auto& turn = after.locals[1].rotation;
    turn = {-turn.x, -turn.y, -turn.z, -turn.w};
    auto seam = seamBetween(model, before, after);

    check(near(seam.angle, 0.f));
    check(near(seam.distance, 0.f));
};

auto tBodySeamSame = test("PoseSeam/samePosesHaveNone") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    pose.locals[1].rotation = bentBy(0.7f);
    auto seam = seamBetween(model, pose, pose);

    check(seam.movedNode == -1);
    check(seam.distance == 0.f);
    check(seam.turnedNode == -1);
    check(seam.angle == 0.f);
};
