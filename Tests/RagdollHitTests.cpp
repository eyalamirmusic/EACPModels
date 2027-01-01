#include "RagdollTestHelpers.h"

#include <string>

using namespace nano;
using namespace EACPModels;
using namespace RagdollTestHelpers;
using TestHelpers::near;

namespace
{
constexpr auto hitAt = 2.f;
constexpr auto chestPush = Vec3 {0.f, 0.f, -40.f};

struct StruckFighter
{
    void loosenAll(const Physics::BoneYield& yield)
    {
        auto& ragdoll = fighter.ragdoll;

        for (int i = 0; i < ragdoll.getBoneCount(); ++i)
        {
            if (i != ragdoll.findBone("foot_l") && i != ragdoll.findBone("foot_r"))
                reaction.loosen(i, yield);
        }
    }

    void step(const Vec3& impulse = {})
    {
        fighter.seconds += physicsStep;
        auto& ragdoll = fighter.ragdoll;
        reaction.applyTo(ragdoll, physicsStep);
        ragdoll.update(fighterMove(fighter.seconds), {}, physicsStep);

        if (length(impulse) > 0.f)
        {
            auto chest = ragdoll.findBone("spine_03");
            reaction.push(
                chest, impulse, ragdoll.getTarget(chest).position, 2 * physicsStep);
        }

        reaction.pushBodies(fighter.world, ragdoll, physicsStep);
        fighter.world.step(physicsStep);
        record.add(fighter);
        furthest = std::max(furthest, fighter.distanceFromAnimation("spine_03"));
    }

    Fighter fighter;
    Physics::HitReaction reaction {};
    MotionRecord record {};
    float furthest = 0.f;
};

StruckFighter standingFighter(Physics::World& world)
{
    auto struck = StruckFighter {.fighter = placeFighter(world, fighterMove(hitAt))};
    struck.fighter.seconds = hitAt;
    return struck;
}
} // namespace

auto tHitReturns = test("PhysicsHit/struckBodyGivesWayAndReturns") = []
{
    auto world = worldWithGround();
    auto struck = standingFighter(world);
    struck.step();
    check(struck.furthest < 1e-4f);

    struck.loosenAll({.firmness = 0.1f});
    struck.step(chestPush);

    for (int i = 0; i < stepsIn(0.3f); ++i)
        struck.step();

    check(struck.reaction.isUnderWay());
    check(struck.furthest > 0.02f, std::to_string(struck.furthest));

    for (int i = 0; i < stepsIn(0.8f); ++i)
        struck.step();

    check(!struck.reaction.isUnderWay());
    check(struck.fighter.ragdoll.hasJoined());
    check(struck.fighter.distanceFromAnimation("spine_03") < 1e-4f);
    check(struck.fighter.distanceFromAnimation("neck_01") < 1e-4f);
    check(struck.fighter.distanceFromAnimation("hand_l") < 1e-4f);
    check(struck.record.separation < 0.02f,
          std::to_string(struck.record.separation));
};

auto tHitAgain = test("PhysicsHit/secondBlowStartsTheRecoveryOver") = []
{
    auto world = worldWithGround();
    auto struck = standingFighter(world);
    auto chest = struck.fighter.ragdoll.findBone("spine_03");
    struck.loosenAll({.firmness = 0.1f});

    for (int i = 0; i < stepsIn(0.35f); ++i)
        struck.step();

    auto recovering = struck.fighter.ragdoll.getStrength(chest);
    check(recovering > 0.1f && recovering < 1.f, std::to_string(recovering));

    struck.reaction.loosen(chest, {.firmness = 0.9f, .looseSeconds = 0.3f});
    struck.step();
    check(std::abs(struck.fighter.ragdoll.getStrength(chest) - recovering) < 0.1f);

    for (int i = 0; i < stepsIn(0.4f); ++i)
        struck.step();

    check(struck.reaction.isUnderWay());

    for (int i = 0; i < stepsIn(1.f); ++i)
        struck.step();

    check(!struck.reaction.isUnderWay());
    check(struck.fighter.ragdoll.hasJoined());
};

auto tHitPush = test("PhysicsHit/pushIsSpreadOverItsTime") = []
{
    auto space = emptySpace();
    auto fighter = placeFighter(space, fighterMove(0.f));
    auto reaction = Physics::HitReaction {};
    auto chest = fighter.ragdoll.findBone("spine_03");
    auto& body = fighter.bodyOf(chest);
    body.kinematic = false;
    reaction.push(chest,
                  {0.f, 0.f, 12.f},
                  fighter.ragdoll.getTarget(chest).position,
                  2.f * physicsStep);

    reaction.pushBodies(space, fighter.ragdoll, physicsStep);
    check(near(body.velocity.z * body.mass.mass, 6.f, 1e-3f));
    reaction.pushBodies(space, fighter.ragdoll, physicsStep);
    check(near(body.velocity.z * body.mass.mass, 12.f, 1e-3f));
    reaction.pushBodies(space, fighter.ragdoll, physicsStep);
    check(near(body.velocity.z * body.mass.mass, 12.f, 1e-3f));
};
