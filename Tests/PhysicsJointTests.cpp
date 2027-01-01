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
constexpr auto rodHalfLength = 0.3f;

Physics::Body rodAlongX()
{
    auto rod = solidBody(Physics::Capsule {0.05f, 0.25f}, {rodHalfLength, 0.f, 0.f});
    rod.placement.orientation = turnAboutZ(-90.f);
    rod.angularDamping = 0.f;
    return rod;
}

// The rod's own y axis runs along it, away from the joint, which sits at the
// world's origin with the axes the world has.
Physics::Joint heldAtOrigin(Physics::BodyId rod, const Physics::JointLimits& limits)
{
    auto frame = Physics::Placement {.position = {0.f, -rodHalfLength, 0.f},
                                     .orientation = turnAboutZ(90.f)};
    return {.b = {.body = rod, .frame = frame}, .limits = limits};
}

struct HeldRod
{
    Physics::World world;
    Physics::BodyId rod = Physics::noBody;
    Physics::JointId joint = Physics::noJoint;

    const Physics::Body& getRod() const { return world.getBody(rod); }
    Physics::JointState measure() const { return world.measureJoint(joint); }
};

HeldRod holdRod(const Physics::JointLimits& limits,
                const Physics::WorldSettings& settings = {})
{
    auto held = HeldRod {.world = Physics::World {settings}};
    held.rod = held.world.addBody(rodAlongX());
    held.joint = held.world.addJoint(heldAtOrigin(held.rod, limits));
    return held;
}

float inertiaAboutEnd()
{
    auto mass = rodAlongX().mass;
    return mass.inertia.x + mass.mass * rodHalfLength * rodHalfLength;
}

Physics::JointDrive springTowards(const Quat& target, float cyclesPerSecond)
{
    auto rate = 2.f * std::numbers::pi_v<float> * cyclesPerSecond;
    return {.target = target,
            .stiffness = inertiaAboutEnd() * rate * rate,
            .damping = 2.f * inertiaAboutEnd() * rate};
}

float anglePast(const Vec3& direction, const Physics::Body& rod)
{
    auto along = rod.placement.orientation * Vec3 {0.f, 1.f, 0.f};
    return std::acos(std::clamp(dot(along, direction), -1.f, 1.f));
}

// How far a driven rod still is from its target after a while.
float errorAfter(float seconds, int substeps)
{
    auto held = holdRod(Physics::BallLimits {}, {.substeps = substeps});
    auto target = turnAboutZ(60.f - 90.f);
    held.world.getJoint(held.joint).drive = springTowards(target, 3.f);
    runFor(held.world, seconds);
    return anglePast(target * Vec3 {0.f, 1.f, 0.f}, held.getRod());
}

void pushAbout(HeldRod& held, const Vec3& axis, float speed)
{
    auto& body = held.world.getBody(held.rod);
    body.angularVelocity = axis * speed;
    body.velocity = cross(body.angularVelocity, body.placement.position);
}
} // namespace

auto tJointPendulum = test("PhysicsJoints/ballJointSwingsAsAPendulum") = []
{
    auto held = holdRod(Physics::BallLimits {});
    auto start = turnAboutZ(-80.f);
    auto& body = held.world.getBody(held.rod);
    body.placement = {.position = start * Vec3 {rodHalfLength, 0.f, 0.f},
                      .orientation = start * turnAboutZ(-90.f)};

    auto crossings = Vector<float> {};
    auto separation = 0.f;
    auto last = body.placement.position.x;

    for (int i = 1; i <= stepsIn(4.f); ++i)
    {
        held.world.step(physicsStep);
        separation = std::max(separation, held.measure().separation);

        auto now = held.getRod().placement.position.x;
        if (last > 0.f && now <= 0.f)
            crossings.add((static_cast<float>(i) - now / (now - last))
                          * physicsStep);
        last = now;
    }

    auto expected = 2.f * std::numbers::pi_v<float>
                    * std::sqrt(inertiaAboutEnd()
                                / (held.getRod().mass.mass * 9.81f * rodHalfLength));
    check(separation < 1e-3f);
    check(crossings.size() >= 3);
    check(near(crossings[2] - crossings[1], expected, expected * 0.02f));
};

auto tJointHinge = test("PhysicsJoints/hingeStaysOnItsAxisAndInsideItsLimits") = []
{
    // The axes the joint frames share are the world's: x runs along the rod, so
    // both ends are turned for the hinge to be about z.
    auto held = holdRod(Physics::HingeLimits {{.lowest = 0.f, .highest = 1.f}},
                        {.gravity = {}});
    auto toHinge = Quat::fromAxisAngle({0.f, 1.f, 0.f}, radiansOf(-90.f));
    auto& joint = held.world.getJoint(held.joint);
    joint.a.frame.orientation = toHinge;
    joint.b.frame.orientation = joint.b.frame.orientation * toHinge;

    for (auto direction: {1.f, -1.f})
    {
        pushAbout(held, {0.05f, 0.1f, direction}, 12.f);
        auto furthest = held.measure().twist;

        for (int i = 0; i < stepsIn(1.f); ++i)
        {
            held.world.step(physicsStep);
            auto state = held.measure();
            check(state.separation < 1e-3f);
            auto tilt = std::hypot(state.swingAboutY, state.swingAboutZ);
            check(tilt < radiansOf(i < 10 ? 3.f : 1.f),
                  std::to_string(i) + ": " + std::to_string(tilt));
            check(state.twist > radiansOf(-2.f));
            check(state.twist < 1.f + radiansOf(2.f));
            furthest = direction > 0.f ? std::max(furthest, state.twist)
                                       : std::min(furthest, state.twist);
        }

        check(near(furthest, direction > 0.f ? 1.f : 0.f, 0.05f));
        check(length(held.getRod().angularVelocity) < 3.f,
              std::to_string(length(held.getRod().angularVelocity)));
    }
};

auto tJointBallLimits = test("PhysicsJoints/ballJointStaysInsideItsCone") = []
{
    auto limits = Physics::BallLimits {
        .swingAboutY = 0.5f, .swingAboutZ = 0.9f, .twist = {-0.3f, 0.6f}};

    for (auto& axis: {Vec3 {0.f, 1.f, 0.f},
                      Vec3 {0.f, 0.f, 1.f},
                      Vec3 {1.f, 0.f, 0.f},
                      Vec3 {-0.6f, 0.4f, -0.7f}})
    {
        auto held = holdRod(limits, {.gravity = {}});
        pushAbout(held, axis, 10.f);
        auto widest = Physics::JointState {};

        for (int i = 0; i < stepsIn(1.f); ++i)
        {
            held.world.step(physicsStep);
            auto state = held.measure();
            widest.swingAboutY = std::max(widest.swingAboutY, state.swingAboutY);
            widest.swingAboutZ = std::max(widest.swingAboutZ, state.swingAboutZ);
            widest.twist = std::max(widest.twist, state.twist);
            check(state.overLimit < radiansOf(2.f));
            check(state.separation < 1e-3f);
        }

        if (axis.y == 1.f)
            check(near(widest.swingAboutY, 0.5f, 0.05f));
        if (axis.z == 1.f)
            check(near(widest.swingAboutZ, 0.9f, 0.05f));
        if (axis.x == 1.f)
            check(near(widest.twist, 0.6f, 0.05f));
    }
};

auto tJointDrive = test("PhysicsJoints/stiffDriveHoldsAgainstGravity") = []
{
    auto target = turnAboutZ(60.f - 90.f);
    auto held = holdRod(Physics::BallLimits {});
    held.world.getJoint(held.joint).drive = springTowards(target, 8.f);
    runFor(held.world, 2.f);

    auto direction = target * Vec3 {0.f, 1.f, 0.f};
    check(anglePast(direction, held.getRod()) < radiansOf(2.f));

    auto settled = held.getRod().placement.orientation;
    runFor(held.world, 0.5f);
    auto drift =
        Physics::rotationBetween(settled, held.getRod().placement.orientation);
    check(length(drift) < radiansOf(0.1f));

    held.world.getJoint(held.joint).drive = {};
    runFor(held.world, 0.5f);
    check(anglePast(direction, held.getRod()) > radiansOf(45.f));
};

auto tJointSubsteps = test("PhysicsJoints/drivesActAlikeWhateverTheSubsteps") = []
{
    for (auto seconds: {0.05f, 0.1f, 0.2f, 1.f})
        check(near(errorAfter(seconds, 5), errorAfter(seconds, 20), radiansOf(3.f)));

    check(errorAfter(0.05f, 10) > radiansOf(10.f));
};

auto tJointDamping = test("PhysicsJoints/dampedJointsStopSwinging") = []
{
    auto held = holdRod(Physics::BallLimits {});
    held.world.getJoint(held.joint).damping = 4.f;
    runFor(held.world, 5.f);
    check(speedOf(held.getRod()) < 0.02f);
    check(anglePast({0.f, -1.f, 0.f}, held.getRod()) < radiansOf(2.f));
};

auto tJointRemoval = test("PhysicsJoints/removingABodyTakesItsJoints") = []
{
    auto held = holdRod(Physics::BallLimits {});
    auto other = held.world.addBody(rodAlongX());
    auto kept = held.world.addJoint(heldAtOrigin(other, Physics::BallLimits {}));

    held.world.removeBody(held.rod);
    check(!held.world.hasJoint(held.joint));
    check(held.world.hasJoint(kept));

    held.world.removeJoint(kept);
    check(!held.world.hasJoint(kept));
    runFor(held.world, 0.5f);
    check(held.world.getBody(other).placement.position.y < -1.f);
};
