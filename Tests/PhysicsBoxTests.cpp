#include "RagdollTestHelpers.h"

#include <cmath>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace RagdollTestHelpers;
using TestHelpers::near;

namespace
{
constexpr auto crateHalf = Vec3 {0.21f, 0.145f, 0.21f};
constexpr auto crateWeight = 8.f;

Physics::Body
    weighing(const Physics::Shape& shape, const Vec3& position, float kilos)
{
    return {.shape = shape,
            .placement = {.position = position},
            .mass = Physics::massForWeight(shape, kilos)};
}

Physics::Body crateAt(const Vec3& position)
{
    return weighing(Physics::Box {crateHalf}, position, crateWeight);
}

Vector<Physics::BodyId>
    addCrates(Physics::World& world, int across, int high, const Vec3& foot = {})
{
    auto crates = Vector<Physics::BodyId> {};
    for (int row = 0; row < high; ++row)
    {
        for (int i = 0; i < across; ++i)
        {
            auto side = static_cast<float>(2 * i - across + 1) * crateHalf.x;
            auto height = static_cast<float>(2 * row + 1) * crateHalf.y;
            crates.add(world.addBody(crateAt(foot + Vec3 {side, height, 0.f})));
        }
    }
    return crates;
}

bool allAsleep(const Physics::World& world)
{
    for (auto id: world.getBodies())
        if (!world.isAsleep(id))
            return false;

    return true;
}

float lowestOfAll(const Physics::World& world)
{
    auto lowest = 100.f;
    for (auto id: world.getBodies())
        lowest = std::min(lowest, lowestPointOf(world.getBody(id)));
    return lowest;
}

float deepestOverlap(const Physics::World& world)
{
    auto touches = Vector<Physics::Touch> {};
    for (auto a: world.getBodies())
    {
        for (auto b: world.getBodies())
        {
            auto& bodyA = world.getBody(a);
            auto& bodyB = world.getBody(b);
            if (a < b)
                Physics::findTouches(bodyA.shape,
                                     bodyA.placement,
                                     bodyB.shape,
                                     bodyB.placement,
                                     0.f,
                                     touches);
        }
    }

    auto deepest = 0.f;
    for (auto& touch: touches)
        deepest = std::max(deepest, dot(touch.onB - touch.onA, touch.normal));
    return deepest;
}

// How far the body's most upright side is from vertical, as one minus a cosine.
float leanOf(const Physics::Body& body)
{
    auto up = body.placement.orientation.conjugate() * Vec3 {0.f, 1.f, 0.f};
    auto upright = max(up, -up);
    return 1.f - std::max({upright.x, upright.y, upright.z});
}

Physics::World worldWithCrates(int across, int high)
{
    auto world = worldWithGround();
    addCrates(world, across, high);
    return world;
}

Physics::World scatterScene()
{
    auto world = worldWithCrates(2, 3);
    auto body = weighing(Physics::Capsule {0.15f, 0.3f}, {0.1f, 0.5f, -1.2f}, 20.f);
    body.placement.orientation = turnAboutZ(90.f);
    body.velocity = {0.f, 0.f, 6.f};
    body.angularDamping = 3.f;
    world.addBody(body);
    return world;
}

Physics::World slopeWithBox(float degrees, float friction)
{
    auto world = Physics::World {};
    auto tilt = turnAboutZ(degrees);
    auto surface = Physics::Surface {.friction = friction};
    auto up = tilt * Vec3 {0.f, 1.f, 0.f};
    world.addStatic({.shape = Physics::Plane {.normal = up}, .surface = surface});

    auto box = crateAt(up * crateHalf.y);
    box.placement.orientation = tilt;
    box.surface = surface;
    world.addBody(box);
    return world;
}
} // namespace

auto tBoxMass = test("PhysicsBoxes/massAndReachFollowTheSides") = []
{
    auto box = Physics::Box {{0.5f, 1.f, 1.5f}};
    auto mass = Physics::massForWeight(box, 12.f);
    check(near(mass.mass, 12.f));
    check(near(mass.inertia, {13.f, 10.f, 5.f}, 1e-3f));

    auto turned = Physics::Placement {.orientation = turnAboutZ(90.f)};
    auto bounds = Physics::boundsOf(box, turned);
    check(near(bounds.maximum, {1.f, 0.5f, 1.5f}, 1e-4f));
    check(near(
        Physics::reachAlong(box, turned.orientation, {1.f, 0.f, 0.f}), 1.f, 1e-4f));
};

auto tBoxFlat = test("PhysicsBoxes/boxDroppedFlatRestsFlat") = []
{
    auto world = worldWithGround();
    auto id = world.addBody(crateAt({0.f, 0.6f, 0.f}));
    runFor(world, 2.f);

    auto& body = world.getBody(id);
    check(near(body.placement.position, {0.f, crateHalf.y, 0.f}, 1e-3f));
    check(leanOf(body) < 1e-5f);
    check(world.isAsleep(id));
};

auto tBoxCorner = test("PhysicsBoxes/boxDroppedOnACornerEndsOnAFace") = []
{
    auto world = worldWithGround();
    auto box = crateAt({0.f, 0.8f, 0.f});
    box.placement.orientation = Quat::fromEuler({0.7f, 0.3f, 0.6f});
    auto id = world.addBody(box);
    runFor(world, 4.f);

    check(leanOf(world.getBody(id)) < 1e-5f,
          std::to_string(leanOf(world.getBody(id))));
    check(near(lowestPointOf(world.getBody(id)), 0.f, 1e-3f));
    check(world.isAsleep(id));
};

auto tBoxSlope = test("PhysicsBoxes/boxSlidesOnlyPastTheFrictionAngle") = []
{
    constexpr auto friction = 0.4f;

    for (auto sleeps: {true, false})
    {
        auto held = slopeWithBox(19.f, friction);
        held.settings.sleep.enabled = sleeps;
        runFor(held, 3.f);
        auto& still = held.getBody(held.getBodies()[0]);
        auto start = turnAboutZ(19.f) * Vec3 {0.f, crateHalf.y, 0.f};
        auto crept = length(still.placement.position - start);
        check(crept < 2e-3f, std::to_string(crept));
    }

    auto sliding = slopeWithBox(27.f, friction);
    runFor(sliding, 1.f);
    auto& body = sliding.getBody(sliding.getBodies()[0]);
    auto expected =
        9.81f * (std::sin(radiansOf(27.f)) - friction * std::cos(radiansOf(27.f)));
    check(near(speedOf(body), expected, 0.1f), std::to_string(speedOf(body)));
    check(length(body.angularVelocity) < 0.05f);
};

auto tBoxStack = test("PhysicsBoxes/stackOfCratesStandsStill") = []
{
    for (auto sleeps: {true, false})
    {
        for (auto across: {1, 2})
        {
            auto world = worldWithCrates(across, 3);
            world.settings.sleep.enabled = sleeps;
            auto placed = Vector<Vec3> {};
            for (auto id: world.getBodies())
                placed.add(world.getBody(id).placement.position);

            runFor(world, 10.f);

            auto furthest = 0.f;
            for (int i = 0; i < placed.size(); ++i)
            {
                auto& body = world.getBody(world.getBodies()[i]);
                furthest =
                    std::max(furthest, length(body.placement.position - placed[i]));
            }
            check(furthest < 1e-3f, std::to_string(furthest));
            check(allAsleep(world) == sleeps);
        }
    }
};

auto tBoxScatter = test("PhysicsBoxes/struckStackScattersAndSettles") = []
{
    auto world = scatterScene();
    auto placed = Vector<Vec3> {};
    for (auto id: world.getBodies())
        placed.add(world.getBody(id).placement.position);

    auto settledAfter = 0.f;
    while (!allAsleep(world) && settledAfter < 8.f)
    {
        world.step(physicsStep);
        settledAfter += physicsStep;
    }

    auto scattered = 0;
    for (int i = 0; i < placed.size() - 1; ++i)
    {
        auto& body = world.getBody(world.getBodies()[i]);
        scattered += length(body.placement.position - placed[i]) > 0.5f ? 1 : 0;
    }

    check(allAsleep(world), std::to_string(settledAfter));
    check(lowestOfAll(world) > -2e-3f, std::to_string(lowestOfAll(world)));
    check(deepestOverlap(world) < 3e-3f, std::to_string(deepestOverlap(world)));
    check(scattered >= 2, std::to_string(scattered));
};

auto tBoxRounded = test("PhysicsBoxes/roundedBodiesRestOnABox") = []
{
    auto world = worldWithGround();
    auto top = 2.f * crateHalf.y;
    world.addBody(crateAt({0.f, crateHalf.y, 0.f}));
    world.addBody(crateAt({2.f, crateHalf.y, 0.f}));
    auto ball = world.addBody(
        weighing(Physics::Sphere {0.1f}, {0.05f, top + 0.15f, 0.03f}, 4.f));
    auto rod =
        weighing(Physics::Capsule {0.08f, 0.3f}, {2.03f, top + 0.12f, 0.02f}, 10.f);
    rod.placement.orientation = turnAboutZ(90.f);
    auto rodId = world.addBody(rod);
    runFor(world, 3.f);

    check(near(world.getBody(ball).placement.position.y, top + 0.1f, 2e-3f));
    check(near(world.getBody(rodId).placement.position.y, top + 0.08f, 2e-3f));
    check(allAsleep(world));
};

auto tBoxStatic = test("PhysicsBoxes/boxRestsOnAndAgainstAStaticBox") = []
{
    auto world = worldWithGround();
    auto turn = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.5f);
    world.addStatic(
        {.shape = OrientedBox {{0.f, 0.25f, 0.f}, {0.5f, 0.25f, 0.5f}, turn}});
    auto above = world.addBody(crateAt({0.1f, 0.7f, 0.1f}));

    auto side = turn * Vec3 {1.f, 0.f, 0.f};
    auto pushed = crateAt(side * 1.2f + Vec3 {0.f, crateHalf.y, 0.f});
    pushed.placement.orientation = turn;
    pushed.velocity = side * -4.f;
    auto beside = world.addBody(pushed);
    runFor(world, 3.f);

    check(
        near(world.getBody(above).placement.position.y, 0.5f + crateHalf.y, 1e-3f));
    auto distance = dot(world.getBody(beside).placement.position, side);
    check(near(distance, 0.5f + crateHalf.x, 5e-3f), std::to_string(distance));
    check(allAsleep(world));
};

auto tBoxWakes = test("PhysicsBoxes/sleepingBoxWakesOnlyWhenDisturbed") = []
{
    auto world = worldWithGround();
    auto crates = addCrates(world, 1, 2);
    runFor(world, 1.5f);
    check(allAsleep(world));
    check(world.getContacts().size() == 2);

    auto before = world.getBody(crates[1]);
    auto passing = weighing(Physics::Sphere {0.1f}, {-1.f, 0.4f, 0.325f}, 5.f);
    passing.velocity = {5.f, 1.f, 0.f};
    auto ball = world.addBody(passing);
    for (int i = 0; i < stepsIn(0.5f); ++i)
    {
        world.step(physicsStep);
        check(world.isAsleep(crates[0]) && world.isAsleep(crates[1]));
    }
    check(world.getBody(ball).placement.position.x > 1.f);
    check(sameBits(world.getBody(crates[1]), before));

    world.applyImpulse(crates[1], {8.f, 0.f, 0.f}, before.placement.position);
    check(!world.isAsleep(crates[0]) && !world.isAsleep(crates[1]));
    world.step(physicsStep);
    check(world.getBody(crates[1]).placement.position.x > 0.005f);

    world.removeBody(ball);
    runFor(world, 2.f);
    check(allAsleep(world));

    auto thrown = weighing(Physics::Sphere {0.1f}, {-1.f, 0.4f, 0.f}, 5.f);
    thrown.velocity = {8.f, 0.f, 0.f};
    auto resting = world.getBody(crates[1]).placement.position;
    world.addBody(thrown);
    runFor(world, 0.5f);
    check(length(world.getBody(crates[1]).placement.position - resting) > 0.02f);
};

auto tBoxSupport = test("PhysicsBoxes/sleepersWakeWhenTheirSupportGoes") = []
{
    auto world = worldWithGround();
    auto shelf = crateAt({0.f, 1.f, 0.f});
    shelf.kinematic = true;
    auto shelfId = world.addBody(shelf);
    auto lower = world.addBody(crateAt({0.f, 1.f + 2.f * crateHalf.y, 0.f}));
    auto upper = world.addBody(crateAt({0.f, 1.f + 4.f * crateHalf.y, 0.f}));
    runFor(world, 1.f);
    check(world.isAsleep(lower) && world.isAsleep(upper));
    check(!world.isAsleep(shelfId));

    world.moveKinematic(shelfId, {.position = {0.f, 0.99f, 0.f}}, physicsStep);
    world.step(physicsStep);
    check(!world.isAsleep(lower) && !world.isAsleep(upper));
    world.getBody(shelfId).velocity = {};
    runFor(world, 1.5f);
    check(world.isAsleep(lower) && world.isAsleep(upper));

    world.removeBody(shelfId);
    runFor(world, 2.f);
    check(near(world.getBody(lower).placement.position.y, crateHalf.y, 2e-3f));
    check(world.isAsleep(lower) && world.isAsleep(upper));

    world.getBody(lower).placement.position.x += 1.f;
    runFor(world, 1.5f);
    check(near(world.getBody(upper).placement.position.y, crateHalf.y, 2e-3f));
};

auto tBoxRagdoll = test("PhysicsBoxes/thrownRagdollKnocksAStackOver") = []
{
    auto world = worldWithGround();
    auto pose = fighterMove(0.f);
    auto fighter = placeFighter(world, pose);
    auto hips = fighter.bodyOf(0).placement.position;
    auto crates = addCrates(world, 2, 3, {hips.x, 0.f, hips.z + 1.2f});
    auto top = world.getBody(crates[5]).placement.position;

    for (int i = 0; i < stepsIn(1.f); ++i)
        fighter.step(pose, {});
    for (int bone = 0; bone < fighter.ragdoll.getBoneCount(); ++bone)
        check(!world.isAsleep(fighter.ragdoll.getBody(bone)));
    check(world.isAsleep(crates[5]));

    fighter.ragdoll.setMode(BoneMode::Limp);
    throwAll(fighter, {0.f, 1.f, 6.f});
    auto seconds = 0.f;
    while (!allAsleep(world) && seconds < 10.f)
    {
        fighter.step(pose, {});
        seconds += physicsStep;
    }

    check(allAsleep(world), std::to_string(seconds));
    check(length(world.getBody(crates[5]).placement.position - top) > 0.4f);
    check(lowestOfAll(world) > -0.02f, std::to_string(lowestOfAll(world)));

    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.step(pose, {});
    check(!world.isAsleep(fighter.ragdoll.getBody(0)));
};

auto tBoxBricks = test("PhysicsBoxes/thrownBricksSettle") = []
{
    auto world = worldWithGround();
    for (int i = 0; i < 30; ++i)
    {
        auto turn = static_cast<float>(i) * 2.4f;
        auto row = static_cast<float>(i / 6);
        auto out = Vec3 {std::cos(turn), 0.f, std::sin(turn)};
        auto brick = weighing(Physics::Box {{0.1f, 0.035f, 0.05f}},
                              out * 0.25f + Vec3 {0.f, 1.f + 0.2f * row, 0.f},
                              2.5f);
        brick.placement.orientation = Quat::fromEuler({turn, row, 0.5f * turn});
        brick.velocity = out * 2.f + Vec3 {1.f, -3.f, 0.f};
        brick.angularVelocity = {3.f * std::sin(turn * 3.f), 4.f, turn * 0.1f};
        world.addBody(brick);
    }

    auto lowest = 0.f;
    auto seconds = 0.f;
    while (!allAsleep(world) && seconds < 6.f)
    {
        world.step(physicsStep);
        lowest = std::min(lowest, lowestOfAll(world));
        seconds += physicsStep;
    }

    check(allAsleep(world), std::to_string(seconds));
    check(lowest > -0.02f, std::to_string(lowest));
    check(lowestOfAll(world) > -1e-3f, std::to_string(lowestOfAll(world)));
    check(deepestOverlap(world) < 3e-3f, std::to_string(deepestOverlap(world)));
};

auto tBoxRepeat = test("PhysicsBoxes/scatterRunsAreBitIdentical") = []
{
    auto first = scatterScene();
    auto second = scatterScene();

    for (int i = 0; i < stepsIn(5.f); ++i)
    {
        first.step(physicsStep);
        second.step(physicsStep);
        for (auto id: first.getBodies())
            check(sameBits(first.getBody(id), second.getBody(id))
                  && first.isAsleep(id) == second.isAsleep(id));
    }
};
