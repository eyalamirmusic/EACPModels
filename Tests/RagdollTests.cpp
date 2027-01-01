#include "RagdollTestHelpers.h"

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
using namespace RagdollTestHelpers;

namespace
{
Fighter driveFighter(Physics::World& world)
{
    auto fighter = placeFighter(world, fighterMove(0.f));
    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.ragdoll.setPull(0, {.position = 1.f, .rotation = 1.f});
    return fighter;
}

Fighter dropLimp(Physics::World& world, const Mat4& placement = {})
{
    auto fighter = placeFighter(world, restPose(fighterModel()), placement);
    fighter.ragdoll.setMode(BoneMode::Limp);
    return fighter;
}

void nudgeBones(Fighter& fighter, int start)
{
    constexpr auto nudge = 1e-4f;

    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
    {
        auto turn = static_cast<float>(start * 7 + i * 3);
        fighter.bodyOf(i).velocity +=
            Vec3 {std::sin(turn), std::sin(turn * 2.f), std::cos(turn)} * nudge;
    }
}

float fastestBoneOf(const Fighter& fighter)
{
    auto record = MotionRecord {};
    record.add(fighter);
    return record.fastest;
}

MotionRecord fallFor(Fighter& fighter, float seconds)
{
    auto record = MotionRecord {};
    for (int step = 0; step < stepsIn(seconds); ++step)
    {
        fighter.step();
        record.add(fighter);
    }

    return record;
}

bool sameWorlds(const Physics::World& a, const Physics::World& b)
{
    auto ids = a.getBodies();
    return std::all_of(ids.begin(),
                       ids.end(),
                       [&](auto id)
                       { return sameBits(a.getBody(id), b.getBody(id)); });
}

// Follows, is struck and driven, then falls.
Physics::World knockOut()
{
    auto world = worldWithGround();
    auto fighter = placeFighter(world, fighterMove(0.f));
    fighter.run(0.3f);

    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.ragdoll.setPull(0, {.position = 1.f, .rotation = 1.f});
    auto& chest = fighter.bodyOf("spine_03");
    world.applyImpulse(fighter.ragdoll.getBody(fighter.ragdoll.findBone("spine_03")),
                       {20.f, 0.f, -60.f},
                       chest.placement.position);
    fighter.run(0.3f);

    fighter.ragdoll.setMode(BoneMode::Limp);
    fighter.run(1.f);
    return world;
}
} // namespace

auto tRagdollBuild = test("PhysicsRagdoll/humanoidRagdollFitsTheRig") = []
{
    auto world = worldWithGround();
    auto fighter = placeFighter(world, restPose(fighterModel()));
    auto mass = 0.f;

    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
    {
        auto& body = world.getBody(fighter.ragdoll.getBody(i));
        mass += body.mass.mass;
        check(lowestPointOf(body) > -0.005f);
        check(fighter.ragdoll.findBone(fighter.ragdoll.getBody(i)) == i);

        if (auto joint = fighter.ragdoll.getJoint(i); joint != Physics::noJoint)
        {
            check(world.measureJoint(joint).separation < 1e-5f);
            check(world.measureJoint(joint).overLimit < 1e-3f);
        }
    }

    check(fighter.ragdoll.getBoneCount() == 16);
    check(near(mass, 75.f, 1e-3f));

    fighter.ragdoll.removeFromWorld();
    check(world.getBodies().empty());

    auto missing = Physics::humanoidRagdoll();
    missing.bones.back().joint = "tail";
    check(!Physics::Ragdoll::create(
        world, fighterModel(), missing, restPose(fighterModel())));
    check(world.getBodies().empty());
};

auto tRagdollFollow = test("PhysicsRagdoll/followedPoseReadsBackAsItWas") = []
{
    auto world = worldWithGround();
    auto placement = Mat4::translation({3.f, 0.5f, -2.f}) * Mat4::rotationY(1.1f)
                     * Mat4::scale(1.2f);
    auto fighter = placeFighter(world, fighterMove(0.f), placement);

    for (int i = 1; i <= 30; ++i)
    {
        auto pose = fighterMove(static_cast<float>(i) * physicsStep);
        fighter.ragdoll.update(pose, placement, physicsStep);
        world.step(physicsStep);

        for (int bone = 0; bone < fighter.ragdoll.getBoneCount(); ++bone)
        {
            auto& body = world.getBody(fighter.ragdoll.getBody(bone));
            auto& target = fighter.ragdoll.getTarget(bone);
            check(near(body.placement.position, target.position, 1e-4f));
            check(length(Physics::rotationBetween(body.placement.orientation,
                                                  target.orientation))
                  < 1e-3f);
        }

        auto read = pose;
        fighter.ragdoll.writeTo(read, placement);

        for (int node = 0; node < pose.locals.size(); ++node)
        {
            auto& before = pose.locals[node];
            auto& after = read.locals[node];
            check(near(before.translation, after.translation, 1e-4f));
            check(eacp::Maths::nearlyEqual(before.rotation, after.rotation, 1e-3f));
        }
    }
};

auto tRagdollLimp = test("PhysicsRagdoll/limpHumanoidCollapsesAndRests") = []
{
    auto world = worldWithGround();
    auto fighter = dropLimp(world);
    auto record = fallFor(fighter, 5.f);

    check(record.lowest > -0.02f);
    check(record.separation < 0.01f);
    check(record.overLimit < radiansOf(12.f), std::to_string(record.overLimit));
    check(fallFor(fighter, 0.1f).overLimit < radiansOf(1.f));
    check(fighter.bodyOf("neck_01").placement.position.y < 0.5f);
    check(fighter.bodyOf("pelvis").placement.position.y < 0.4f);
    check(fastestBoneOf(fighter) < 0.1f, std::to_string(fastestBoneOf(fighter)));
};

// A difference too small to see decides how a body falls, as another compiler's
// rounding would: it has to come to rest whichever way that is.
auto tRagdollNudged = test("PhysicsSettling/limpHumanoidRestsFromNudgedStarts") = []
{
    auto pose = restPose(fighterModel());

    for (int start = 1; start <= 3; ++start)
    {
        auto world = worldWithGround();
        auto fighter = dropLimp(world);
        nudgeBones(fighter, start);

        for (int step = 0; step < stepsIn(5.f); ++step)
            fighter.step(pose, {});

        auto last = MotionRecord {};
        last.add(fighter);
        check(last.fastest < 0.1f,
              std::to_string(start) + ": " + std::to_string(last.fastest));
        check(last.overLimit < radiansOf(1.f),
              std::to_string(start) + ": " + std::to_string(last.overLimit));
    }
};

auto tRagdollWall = test("PhysicsRagdoll/limpHumanoidStaysOutsideAWall") = []
{
    constexpr auto wallFace = 1.5f;
    auto world = worldWithGround();
    world.addStatic({.shape = OrientedBox {.centre = {0.f, 1.5f, wallFace + 0.1f},
                                           .halfExtents = {3.f, 1.5f, 0.1f}}});
    auto fighter = dropLimp(world);
    throwAll(fighter, {0.f, 2.f, 9.f});
    auto record = MotionRecord {};
    auto pelvis = fighter.ragdoll.getBody(0);

    for (int step = 0; step < stepsIn(15.f) && !world.isAsleep(pelvis); ++step)
    {
        fighter.step();
        record.add(fighter);
    }

    check(record.separation < 0.02f);
    check(record.lowest > -0.03f);

    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
    {
        check(world.isAsleep(fighter.ragdoll.getBody(i)),
              std::to_string(fastestBoneOf(fighter)));
        auto& body = world.getBody(fighter.ragdoll.getBody(i));
        auto bounds = Physics::boundsOf(body.shape, body.placement);
        check(bounds.maximum.z < wallFace + 0.02f);
    }
};

auto tRagdollDrive = test("PhysicsRagdoll/drivenHumanoidTracksATake") = []
{
    auto world = worldWithGround();
    auto fighter = driveFighter(world);

    for (int i = 0; i < stepsIn(2.f); ++i)
    {
        fighter.step();
        for (auto joint: {"hand_l", "hand_r", "foot_l", "foot_r"})
            check(fighter.distanceFromAnimation(joint) < 0.05f);
    }
};

auto tRagdollHit = test("PhysicsRagdoll/struckHumanoidGivesAndRecovers") = []
{
    auto world = worldWithGround();
    auto fighter = driveFighter(world);
    fighter.run(0.4f);
    fighter.ragdoll.setStrength(0.3f);

    auto chest = fighter.ragdoll.findBone("spine_03");
    world.applyImpulse(fighter.ragdoll.getBody(chest),
                       {0.f, 0.f, -120.f},
                       fighter.bodyOf("spine_03").placement.position);

    auto furthest = 0.f;
    for (int i = 0; i < stepsIn(0.5f); ++i)
    {
        fighter.step();
        furthest = std::max(furthest, fighter.distanceFromAnimation("spine_03"));
    }

    check(furthest > 0.04f);
    check(furthest < 0.4f);
    check(fighter.distanceFromAnimation("spine_03") < 0.02f,
          std::to_string(furthest) + " "
              + std::to_string(fighter.distanceFromAnimation("spine_03")));
};

auto tRagdollMomentum = test("PhysicsRagdoll/goingLimpKeepsTheAnimationsSpeed") = []
{
    auto world = Physics::World {{.gravity = {}}};
    auto fighter = placeFighter(world, fighterMove(0.f));
    fighter.run(0.8f);

    auto before = Vector<Physics::Body> {};
    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
        before.add(world.getBody(fighter.ragdoll.getBody(i)));

    fighter.ragdoll.setMode(BoneMode::Limp);
    auto momentum = Vec3 {};
    auto kept = Vec3 {};

    for (int i = 0; i < before.size(); ++i)
        check(sameBits(before[i], world.getBody(fighter.ragdoll.getBody(i))));

    fighter.step();

    for (int i = 0; i < before.size(); ++i)
    {
        auto& body = world.getBody(fighter.ragdoll.getBody(i));
        momentum += before[i].velocity * before[i].mass.mass;
        kept += body.velocity * body.mass.mass;
        auto expected =
            before[i].placement.position + before[i].velocity * physicsStep;
        check(near(body.placement.position, expected, 0.01f));
    }

    check(length(momentum) > 5.f);
    check(near(kept, momentum, length(momentum) * 0.05f));
};

auto tRagdollRejoin = test("PhysicsRagdoll/goingBackToFollowingEasesIn") = []
{
    auto world = worldWithGround();
    auto fighter = placeFighter(world, fighterMove(0.f));
    fighter.ragdoll.setMode(BoneMode::Limp);
    fighter.run(0.25f);
    fighter.ragdoll.setMode(BoneMode::Follow);

    for (int i = 0; i < stepsIn(1.5f); ++i)
    {
        auto before = fighter.bodyOf("neck_01").placement.position;
        fighter.step();
        auto moved = fighter.bodyOf("neck_01").placement.position - before;
        check(length(moved) < 8.f * physicsStep,
              std::to_string(length(moved) / physicsStep));
    }

    check(fighter.distanceFromAnimation("neck_01") < 1e-3f);
    check(fighter.distanceFromAnimation("hand_r") < 1e-3f);
};

auto tRagdollMixed = test("PhysicsRagdoll/bonesChangeModeOneByOne") = []
{
    auto world = worldWithGround();
    auto fighter = placeFighter(world, fighterMove(0.f));

    for (auto joint: {"upperarm_l", "lowerarm_l", "hand_l"})
        fighter.ragdoll.setMode(fighter.ragdoll.findBone(joint), BoneMode::Limp);

    fighter.run(1.f);
    check(fighter.distanceFromAnimation("hand_r") < 1e-3f);
    check(fighter.distanceFromAnimation("hand_l") > 0.05f);
    check(fighter.bodyOf("hand_l").placement.position.y
          < fighter.bodyOf("upperarm_l").placement.position.y);
};

auto tRagdollRepeat = test("PhysicsRagdoll/ragdollRunsAreBitIdentical") = []
{ check(sameWorlds(knockOut(), knockOut())); };
