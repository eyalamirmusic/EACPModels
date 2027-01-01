#pragma once

#include "TestHelpers.h"

#include <cmath>
#include <cstring>
#include <numbers>

namespace PhysicsTestHelpers
{
using namespace EACPModels;

inline constexpr auto physicsStep = 1.f / 60.f;
inline constexpr auto waterDensity = 1000.f;

inline Physics::Body solidBody(const Physics::Shape& shape, const Vec3& position)
{
    return {.shape = shape,
            .placement = {.position = position},
            .mass = Physics::massForDensity(shape, waterDensity)};
}

inline float radiansOf(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.f;
}

inline Quat turnAboutZ(float degrees)
{
    return Quat::fromAxisAngle({0.f, 0.f, 1.f}, radiansOf(degrees));
}

inline Physics::World emptySpace()
{
    return Physics::World {{.gravity = {}}};
}

inline Physics::World worldWithGround(const Physics::Surface& surface = {})
{
    auto world = Physics::World {};
    world.addStatic({.shape = Physics::Plane {}, .surface = surface});
    return world;
}

inline int stepsIn(float seconds)
{
    return static_cast<int>(std::lround(seconds / physicsStep));
}

inline void runFor(Physics::World& world, float seconds)
{
    for (int i = 0; i < stepsIn(seconds); ++i)
        world.step(physicsStep);
}

inline float speedOf(const Physics::Body& body)
{
    return length(body.velocity);
}

inline float lowestPointOf(const Physics::Body& body)
{
    return Physics::boundsOf(body.shape, body.placement).minimum.y;
}

inline bool sameBits(const Physics::Body& a, const Physics::Body& b)
{
    return std::memcmp(&a.placement, &b.placement, sizeof(a.placement)) == 0
           && std::memcmp(&a.velocity, &b.velocity, sizeof(a.velocity)) == 0
           && std::memcmp(
                  &a.angularVelocity, &b.angularVelocity, sizeof(a.angularVelocity))
                  == 0;
}
} // namespace PhysicsTestHelpers
