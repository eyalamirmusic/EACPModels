#include "PhysicsTestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
using namespace PhysicsTestHelpers;

namespace
{
Quat lyingAlongX()
{
    return turnAboutZ(90.f);
}

float reboundHeight(float restitution)
{
    constexpr auto radius = 0.1f;
    auto world = worldWithGround({.restitution = restitution});
    auto ball =
        world.addBody(solidBody(Physics::Sphere {radius}, {0.f, 1.f + radius, 0.f}));

    while (world.getContacts().empty())
        world.step(physicsStep);

    auto highest = 0.f;
    for (int i = 0; i < 60; ++i)
    {
        world.step(physicsStep);
        highest =
            std::max(highest, world.getBody(ball).placement.position.y - radius);
    }
    return highest;
}

float slideDownSlope(float degrees, float friction)
{
    auto tilt = turnAboutZ(-degrees);
    auto surface = Physics::Surface {.friction = friction};
    auto world = Physics::World {};
    world.addStatic({.shape = Physics::Plane {.normal = tilt * Vec3 {0.f, 1.f, 0.f}},
                     .surface = surface});

    auto body = solidBody(Physics::Capsule {0.1f, 0.4f}, {});
    body.placement = {.position = tilt * Vec3 {0.f, 0.1f, 0.f},
                      .orientation = tilt * lyingAlongX()};
    body.surface = surface;

    auto start = body.placement.position;
    auto id = world.addBody(body);
    runFor(world, 2.f);
    return length(world.getBody(id).placement.position - start);
}

Physics::World crowdedWorld()
{
    auto world = worldWithGround({.friction = 0.7f, .restitution = 0.2f});
    world.addStatic({.shape = OrientedBox {.centre = {2.f, 1.f, 0.f},
                                           .halfExtents = {0.2f, 1.f, 3.f},
                                           .rotation = turnAboutZ(10.f)}});

    for (int i = 0; i < 48; ++i)
    {
        auto column = static_cast<float>(i % 4);
        auto row = static_cast<float>(i / 4 % 4);
        auto layer = static_cast<float>(i / 16);
        auto shape = i % 3 == 0 ? Physics::Shape {Physics::Sphere {0.2f}}
                                : Physics::Shape {Physics::Capsule {0.1f, 0.25f}};
        auto body = solidBody(shape,
                              {column * 0.4f + layer * 0.07f,
                               0.6f + layer * 0.8f,
                               row * 0.45f - layer * 0.05f});
        body.placement.orientation = turnAboutZ(static_cast<float>(i) * 25.f);
        body.velocity = {static_cast<float>(i % 5), 0.f, 0.f};
        world.addBody(body);
    }
    return world;
}

Vec3 angularMomentumOf(const Physics::Body& body)
{
    return Physics::startMoving(body).applyInertia(body.angularVelocity);
}

bool passesThrough(Physics::World& world)
{
    runFor(world, 1.f);
    auto thrown = world.getBody(world.getBodies()[1]);
    return near(thrown.placement.position, {1.f, 0.f, 0.f}, 1e-3f);
}

Physics::World worldWithThrownBall(const Physics::CollisionFilter& filter)
{
    auto world = emptySpace();
    auto still = solidBody(Physics::Sphere {0.2f}, {});
    auto thrown = solidBody(Physics::Sphere {0.2f}, {-1.f, 0.f, 0.f});
    thrown.velocity = {2.f, 0.f, 0.f};
    thrown.filter = filter;
    world.addBody(still);
    world.addBody(thrown);
    return world;
}
} // namespace

auto tPhysicsDrop = test("Physics/droppedSphereRestsOneRadiusUp") = []
{
    auto world = worldWithGround();
    auto ball = world.addBody(solidBody(Physics::Sphere {0.25f}, {0.f, 2.f, 0.f}));
    runFor(world, 2.f);

    auto& body = world.getBody(ball);
    check(near(body.placement.position, {0.f, 0.25f, 0.f}, 1e-3f));
    check(speedOf(body) < 1e-2f);
};

auto tPhysicsRest = test("Physics/restingBodiesNeitherDriftNorSink") = []
{
    auto world = worldWithGround();
    auto lying = solidBody(Physics::Capsule {0.1f, 0.4f}, {3.f, 0.1f, 2.f});
    lying.placement.orientation =
        Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.7f) * lyingAlongX();
    world.addBody(solidBody(Physics::Sphere {0.25f}, {1.f, 0.25f, -4.f}));
    world.addBody(lying);

    auto starts = Vector<Vec3> {};
    for (auto id: world.getBodies())
        starts.add(world.getBody(id).placement.position);

    runFor(world, 5.f);

    for (int i = 0; i < starts.size(); ++i)
    {
        auto& body = world.getBody(world.getBodies()[i]);
        check(near(body.placement.position, starts[i], 1e-3f));
        check(speedOf(body) < 1e-3f);
    }
};

auto tPhysicsBounce = test("Physics/reboundsToRestitutionSquared") = []
{
    check(near(reboundHeight(0.5f), 0.25f, 0.02f));
    check(near(reboundHeight(0.8f), 0.64f, 0.04f));
    check(reboundHeight(0.f) < 1e-3f);
};

auto tPhysicsSlope = test("Physics/slidesOnlyPastTheFrictionAngle") = []
{
    check(slideDownSlope(20.f, 0.5f) < 1e-3f);
    check(slideDownSlope(25.f, 0.5f) < 1e-3f);

    auto slope = 35.f * std::numbers::pi_v<float> / 180.f;
    auto pull = 9.81f * (std::sin(slope) - 0.5f * std::cos(slope));
    check(near(slideDownSlope(35.f, 0.5f), 0.5f * pull * 4.f, 0.1f));
};

auto tPhysicsMomentum = test("Physics/collidingSpheresConserveMomentum") = []
{
    auto world = emptySpace();
    auto small = solidBody(Physics::Sphere {0.2f}, {-1.f, 0.05f, 0.f});
    auto large = solidBody(Physics::Sphere {0.3f}, {1.f, 0.f, 0.f});
    small.velocity = {4.f, 0.f, 0.f};
    large.velocity = {-1.f, 0.f, 0.f};
    small.surface.restitution = 0.6f;

    auto before =
        small.velocity * small.mass.mass + large.velocity * large.mass.mass;
    auto first = world.addBody(small);
    auto second = world.addBody(large);
    runFor(world, 1.f);

    auto& a = world.getBody(first);
    auto& b = world.getBody(second);
    auto after = a.velocity * a.mass.mass + b.velocity * b.mass.mass;
    check(near(after, before, length(before) * 1e-3f + 1e-2f));
    check(near(b.velocity.x - a.velocity.x, 3.f, 0.1f));
};

auto tPhysicsTopple = test("Physics/tiltedCapsuleFallsFlatAndStops") = []
{
    auto world = worldWithGround();
    auto body = solidBody(Physics::Capsule {0.1f, 0.4f}, {0.f, 1.5f, 0.f});
    body.placement.orientation = turnAboutZ(35.f);
    auto id = world.addBody(body);

    for (int i = 0; i < 300; ++i)
    {
        world.step(physicsStep);
        check(lowestPointOf(world.getBody(id)) > -5e-3f);
    }

    auto& fallen = world.getBody(id);
    auto axis = fallen.placement.orientation * Vec3 {0.f, 1.f, 0.f};
    check(near(axis.y, 0.f, 1e-3f));
    check(near(fallen.placement.position.y, 0.1f, 1e-3f));
    check(speedOf(fallen) < 1e-2f);
    check(length(fallen.angularVelocity) < 1e-2f);
};

auto tPhysicsWall = test("Physics/thrownBodiesStopOutsideAWall") = []
{
    for (auto& shape: {Physics::Shape {Physics::Sphere {0.2f}},
                       Physics::Shape {Physics::Capsule {0.1f, 0.4f}}})
    {
        auto world = worldWithGround();
        world.addStatic({.shape = OrientedBox {.centre = {3.f, 1.f, 0.f},
                                               .halfExtents = {0.2f, 1.f, 2.f}}});
        auto body = solidBody(shape, {0.f, 1.f, 0.f});
        body.velocity = {15.f, 1.f, 0.f};
        auto id = world.addBody(body);
        auto struck = 0.f;

        for (int i = 0; i < 120; ++i)
        {
            world.step(physicsStep);
            auto& thrown = world.getBody(id);
            auto bounds = Physics::boundsOf(thrown.shape, thrown.placement);
            check(bounds.maximum.x < 2.805f);

            for (auto& contact: world.getContacts())
                if (contact.staticShape == 1)
                    struck = std::max(struck, contact.approachSpeed);
        }

        check(struck > 14.f);
        check(world.getBody(id).velocity.x < 0.1f);
    }
};

auto tPhysicsKerb = test("Physics/capsuleRestsAcrossATurnedBox") = []
{
    auto turn = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.6f);
    auto world = Physics::World {};
    world.addStatic({.shape = OrientedBox {.centre = {1.f, 0.5f, 1.f},
                                           .halfExtents = {0.3f, 0.5f, 0.5f},
                                           .rotation = turn}});
    auto body = solidBody(Physics::Capsule {0.1f, 0.6f}, {1.f, 1.2f, 1.f});
    body.placement.orientation = turn * lyingAlongX();
    auto id = world.addBody(body);
    runFor(world, 3.f);

    check(near(world.getBody(id).placement.position, {1.f, 1.1f, 1.f}, 2e-3f));
};

auto tPhysicsSweep = test("Physics/sweptKinematicCapsulePushesASphere") = []
{
    auto world = worldWithGround();
    auto ball = world.addBody(solidBody(Physics::Sphere {0.15f}, {0.f, 0.15f, 0.f}));
    auto leg = solidBody(Physics::Capsule {0.08f, 0.4f}, {-1.f, 0.4f, 0.f});
    leg.kinematic = true;
    auto sweeper = world.addBody(leg);

    for (int i = 1; i <= 60; ++i)
    {
        auto along = -1.f + 2.f * static_cast<float>(i) / 60.f;
        auto target = Physics::Placement {.position = {along, 0.4f, 0.f}};
        world.moveKinematic(sweeper, target, physicsStep);
        world.step(physicsStep);

        auto gap = world.getBody(ball).placement.position.x
                   - world.getBody(sweeper).placement.position.x;
        check(
            near(world.getBody(sweeper).placement.position, target.position, 1e-4f));
        check(gap > 0.225f);
    }

    check(world.getBody(ball).placement.position.x > 1.2f);
};

auto tPhysicsKinematicTurn = test("Physics/kinematicBodiesReachTheirTarget") = []
{
    auto world = emptySpace();
    auto body = solidBody(Physics::Capsule {}, {});
    body.kinematic = true;
    auto id = world.addBody(body);
    auto target = Physics::Placement {{0.2f, 0.1f, -0.3f}, turnAboutZ(-50.f)};
    world.moveKinematic(id, target, physicsStep);
    world.step(physicsStep);

    auto& reached = world.getBody(id).placement;
    check(near(reached.position, target.position, 1e-5f));
    check(std::abs(dot(reached.orientation, target.orientation)) > 0.9999f);
};

auto tPhysicsFilters = test("Physics/filteredBodiesPassThroughEachOther") = []
{
    auto colliding = worldWithThrownBall({});
    check(!passesThrough(colliding));

    auto masked = worldWithThrownBall({.group = 2, .mask = 2});
    check(passesThrough(masked));

    auto paired = worldWithThrownBall({});
    paired.neverCollide(paired.getBodies()[1], paired.getBodies()[0]);
    check(passesThrough(paired));
};

auto tPhysicsImpulse = test("Physics/impulseOffCentreMovesAndSpins") = []
{
    auto world = emptySpace();
    auto body = solidBody(Physics::Capsule {0.1f, 0.4f}, {1.f, 2.f, 3.f});
    body.placement.orientation = lyingAlongX();
    auto id = world.addBody(body);
    world.applyImpulse(id, {0.f, 5.f, 0.f}, {1.3f, 2.f, 3.f});

    auto& struck = world.getBody(id);
    auto spin = 0.3f * 5.f / body.mass.inertia.z;
    check(near(struck.velocity, {0.f, 5.f / body.mass.mass, 0.f}, 1e-4f));
    check(near(struck.angularVelocity, {0.f, 0.f, spin}, spin * 1e-3f));

    runFor(world, 0.5f);
    check(near(struck.placement.position.y, 2.f + 2.5f / body.mass.mass, 1e-3f));
};

auto tPhysicsTumble = test("Physics/tumblingKeepsItsAngularMomentum") = []
{
    auto world = emptySpace();
    auto body = solidBody(Physics::Capsule {0.1f, 0.4f}, {});
    body.angularVelocity = {6.f, 9.f, 2.f};
    body.angularDamping = 0.f;
    auto before = angularMomentumOf(body);
    auto id = world.addBody(body);
    runFor(world, 3.f);

    auto after = angularMomentumOf(world.getBody(id));
    check(near(after, before, length(before) * 0.03f));
};

auto tPhysicsMass = test("Physics/massFollowsTheShape") = []
{
    auto ball = Physics::massForDensity(Physics::Sphere {0.5f}, waterDensity);
    check(near(ball.mass, 523.6f, 0.1f));
    check(near(ball.inertia.x, 0.4f * ball.mass * 0.25f, 1e-2f));

    auto stub = Physics::massForDensity(Physics::Capsule {0.5f, 0.f}, waterDensity);
    check(near(stub.mass, ball.mass, 1e-2f));
    check(near(stub.inertia, ball.inertia, 1e-2f));

    auto rod = Physics::massForWeight(Physics::Capsule {0.01f, 1.f}, 3.f);
    check(near(rod.mass, 3.f));
    check(near(rod.inertia.x, 1.f, 0.03f));
    check(rod.inertia.y < 1e-3f);
};

auto tPhysicsRemove = test("Physics/removingABodyKeepsTheOthersIds") = []
{
    auto world = worldWithGround();
    auto first = world.addBody(solidBody(Physics::Sphere {0.2f}, {0.f, 0.2f, 0.f}));
    auto second = world.addBody(solidBody(Physics::Sphere {0.2f}, {2.f, 0.2f, 0.f}));
    world.removeBody(first);
    world.step(physicsStep);

    check(!world.hasBody(first));
    check(near(world.getBody(second).placement.position.x, 2.f));
    check(world.getContacts().size() == 1);
    check(world.getContacts()[0].a == second);
    check(world.getContacts()[0].b == Physics::noBody);
    check(world.getContacts()[0].staticShape == 0);
    check(world.addBody({}) > second);
};

auto tPhysicsWeight = test("Physics/contactsReportTheWeightTheyCarry") = []
{
    auto world = worldWithGround();
    auto body = solidBody(Physics::Capsule {0.1f, 0.4f}, {0.f, 0.1f, 0.f});
    body.placement.orientation = lyingAlongX();
    world.addBody(body);
    runFor(world, 1.f);

    auto weight = body.mass.mass * 9.81f * physicsStep;
    check(world.getContacts().size() == 1);
    check(near(world.getContacts()[0].impulse, weight, weight * 0.02f));
    check(near(world.getContacts()[0].normal, {0.f, 1.f, 0.f}));
    check(near(world.getContacts()[0].point.y, 0.f, 1e-3f));
};

auto tPhysicsRepeat = test("Physics/runsAreBitIdentical") = []
{
    auto first = crowdedWorld();
    auto second = crowdedWorld();
    runFor(first, 1.5f);
    runFor(second, 1.5f);

    for (auto id: first.getBodies())
    {
        auto& body = first.getBody(id);
        check(sameBits(body, second.getBody(id)));
        check(lowestPointOf(body) > -0.02f);
        check(speedOf(body) < 5.f);
    }
};
