#include "RagdollTestHelpers.h"

#include <cmath>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace RagdollTestHelpers;
using TestHelpers::near;

namespace
{
// What the caps of RagdollSettings come to for a hand or a foot, which moves
// with every joint before it as well as its own.
constexpr auto fastestRecovery = 9.f;
constexpr auto variations = 8;

float amountFrom(int seed, int salt)
{
    auto value =
        std::sin(static_cast<float>(seed * 57 + salt * 131) + 0.7f) * 9137.f;
    return value - std::floor(value);
}

float between(float lowest, float highest, float amount)
{
    return std::lerp(lowest, highest, amount);
}

// Thrown from the middle of a take, and left lying.
Fighter knockDown(Physics::World& world, int seed)
{
    auto pose = fighterMove(between(0.f, 8.f, amountFrom(seed, 1)));
    auto placement = Mat4::rotationY(between(0.f, 6.f, amountFrom(seed, 2)));
    auto fighter = placeFighter(world, pose, placement);
    fighter.ragdoll.setMode(BoneMode::Limp);
    throwAll(fighter,
             {between(-3.f, 3.f, amountFrom(seed, 3)),
              between(0.f, 2.f, amountFrom(seed, 4)),
              between(-3.f, 3.f, amountFrom(seed, 5))});

    for (int i = 0; i < stepsIn(2.2f); ++i)
        fighter.step(pose, placement);

    return fighter;
}

MotionRecord
    hold(Fighter& fighter, const Pose& pose, const Mat4& placement, float seconds)
{
    auto record = MotionRecord {};
    for (int i = 0; i < stepsIn(seconds); ++i)
    {
        fighter.step(pose, placement);
        record.add(fighter);
    }
    return record;
}

std::string describe(int seed, const MotionRecord& record)
{
    return "variation " + std::to_string(seed) + ": "
           + std::to_string(record.fastest) + " m/s, "
           + std::to_string(record.fastestTurn) + " rad/s, gap "
           + std::to_string(record.separation) + ", over "
           + std::to_string(record.overLimit) + ", lowest "
           + std::to_string(record.lowest);
}

void checkEndsOnTheAnimation(const Fighter& fighter)
{
    check(fighter.ragdoll.hasJoined());
    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
    {
        auto& body = fighter.bodyOf(i).placement;
        auto& target = fighter.ragdoll.getTarget(i);
        check(near(body.position, target.position, 1e-4f));
        check(length(Physics::rotationBetween(body.orientation, target.orientation))
              < 1e-3f);
    }
}

// Limp, driven for half a second and then following.
void checkRecovery(int seed, const Pose& pose, const Mat4& offset)
{
    auto world = worldWithGround();
    auto fighter = knockDown(world, seed);
    auto placement = offset * fighter.ragdoll.placementOver(pose);
    auto strength = between(0.2f, 1.f, amountFrom(seed, 6));
    auto lying = MotionRecord {};
    lying.add(fighter);
    check(lying.fastest < 1.5f, "lying " + describe(seed, lying));

    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.ragdoll.setStrength(strength);
    fighter.ragdoll.setPull(0, {.position = strength, .rotation = strength});
    auto driven = hold(fighter, pose, placement, 0.5f);

    check(driven.fastest < fastestRecovery, describe(seed, driven));
    check(driven.separation < 0.02f, describe(seed, driven));
    check(driven.overLimit < radiansOf(8.f), describe(seed, driven));
    check(driven.lowest > -0.04f, describe(seed, driven));

    fighter.ragdoll.setMode(BoneMode::Follow);
    auto followed = MotionRecord {};
    for (int i = 0; i < stepsIn(4.f) && !fighter.ragdoll.hasJoined(); ++i)
    {
        fighter.step(pose, placement);
        followed.add(fighter);
    }

    auto lowestTarget = MotionRecord {};
    lowestTarget.add(fighter);
    check(followed.fastest < fastestRecovery, describe(seed, followed));
    check(followed.separation < 0.02f, describe(seed, followed));
    check(followed.lowest > std::min(lowestTarget.lowest, 0.f) - 0.02f,
          describe(seed, followed));
    checkEndsOnTheAnimation(fighter);
}

float largestStride(const Vector<Vec3>& before, const Vector<Vec3>& after)
{
    auto largest = 0.f;
    for (int i = 0; i < before.size(); ++i)
        largest = std::max(largest, length(after[i] - before[i]));
    return largest;
}

Vector<Vec3> bonePositions(const Fighter& fighter)
{
    auto positions = Vector<Vec3> {};
    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
        positions.add(fighter.bodyOf(i).placement.position);
    return positions;
}
} // namespace

auto tRecoveryStanding = test("PhysicsRecovery/liftsToAStandingPoseAStepAway") = []
{
    auto pose = fighterMove(0.f);
    for (int seed = 0; seed < variations; ++seed)
        checkRecovery(seed, pose, Mat4::translation({1.f, 0.f, 0.6f}));
};

auto tRecoveryLying = test("PhysicsGetUp/settlesIntoALyingPose") = []
{
    auto pose = takePose("cmu_140_01", 0.f);
    for (int seed = 0; seed < variations; ++seed)
        checkRecovery(seed + variations, pose, {});
};

auto tRecoveryRising = test("PhysicsRecovery/settlesIntoAPoseHalfwayUp") = []
{
    auto pose = takePose("cmu_140_01", 1.5f);
    for (int seed = 0; seed < variations; ++seed)
        checkRecovery(seed + 2 * variations, pose, {});
};

auto tRecoveryPlacement = test("PhysicsGetUp/placesATakeWhereTheBodyLies") = []
{
    auto pose = takePose("cmu_140_01", 0.f);
    auto lain = Mat4::translation({3.f, 0.2f, -1.f}) * Mat4::rotationY(2.3f)
                * Mat4::scale(1.1f);
    auto world = worldWithGround();
    auto fighter = placeFighter(world, pose, lain);

    auto raised = Mat4::translation({0.f, 0.2f, 0.f}) * Mat4::scale(1.1f);
    auto found = fighter.ragdoll.placementOver(pose, raised);
    check(fighter.ragdoll.distanceTo(pose, found) < 1e-3f);
    check(fighter.ragdoll.distanceTo(pose, raised) > 1.f);
    check(near(found.column(3).xyz(), lain.column(3).xyz(), 1e-3f));
};

// As an app gets a floored fighter up: the pose he lies in, blended into the
// take.
auto tRecoveryHandover = test("PhysicsGetUp/blendsFromWhereItLiesIntoATake") = []
{
    constexpr auto blendSeconds = 0.8f;

    for (int seed = 0; seed < 4; ++seed)
    {
        auto world = worldWithGround();
        auto fighter = knockDown(world, seed);
        auto start = takePose("cmu_140_01", 0.f);
        auto placement = fighter.ragdoll.placementOver(start);
        auto lying = start;
        fighter.ragdoll.writeTo(lying, placement);
        check(fighter.ragdoll.distanceTo(lying, placement) < 0.01f);

        auto moving = MotionRecord {};
        moving.add(fighter);
        auto before = bonePositions(fighter);
        fighter.ragdoll.setMode(BoneMode::Follow);
        fighter.step(lying, placement);
        auto stride = largestStride(before, bonePositions(fighter)) / physicsStep;
        check(stride < moving.fastest + 0.25f,
              std::to_string(moving.fastest) + " " + std::to_string(stride));

        auto transition = PoseTransition {};
        transition.apply(lying, physicsStep);
        transition.start(blendSeconds);

        for (int i = 1; i <= stepsIn(1.2f); ++i)
        {
            auto take = takePose("cmu_140_01", static_cast<float>(i) * physicsStep);

            before = bonePositions(fighter);
            fighter.step(transition.apply(take, physicsStep), placement);
            auto speed = largestStride(before, bonePositions(fighter)) / physicsStep;
            check(speed < fastestRecovery, std::to_string(speed));
        }

        checkEndsOnTheAnimation(fighter);
    }
};

auto tRecoveryCut = test("PhysicsRecovery/drivenFighterSurvivesACutElsewhere") = []
{
    auto world = worldWithGround();
    auto pose = fighterMove(0.f);
    auto fighter = placeFighter(world, pose);
    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.ragdoll.setPull(0, {.position = 1.f, .rotation = 1.f});
    hold(fighter, pose, {}, 0.2f);

    auto moved = hold(fighter, pose, Mat4::translation({1.5f, 0.f, 0.f}), 1.5f);
    check(moved.fastest < fastestRecovery, describe(0, moved));
    check(fighter.distanceFromAnimation("pelvis") < 0.02f);
};

auto tEasedReturn = test("PhysicsRecovery/easedReturnStartsAndEndsSmoothly") = []
{
    constexpr auto moment = 1e-3f;
    auto way = EasedReturn {.offset = {2.f, 0.f, 0.f}, .velocity = {0.f, 3.f, 0.f}};
    auto speedAt = [&](float seconds)
    { return (way.at(seconds + moment, 1.f) - way.at(seconds, 1.f)) / moment; };

    check(near(way.at(0.f, 1.f), way.offset));
    check(way.at(1.f, 1.f) == Vec3 {});
    check(near(speedAt(0.f), way.velocity, 0.01f));
    check(length(speedAt(1.f - moment)) < 0.01f);
    check(near(speedAt(0.5f), {-3.75f, 0.f, 0.f}, 0.02f));
};
