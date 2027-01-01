#pragma once

#include "../Model/Collision.h"
#include "Shape.h"

#include <cstdint>

namespace EACPModels::Physics
{
// What a World names its bodies by: given out in rising order and never used
// twice.
using BodyId = int;
inline constexpr BodyId noBody = -1;

// Two surfaces that touch rub with the geometric mean of their frictions and
// bounce with the greater of their restitutions.
struct Surface
{
    float friction = 0.6f;
    float restitution = 0.f;
};

// Two things collide when each one's mask holds a bit of the other's group.
struct CollisionFilter
{
    std::uint32_t group = 1;
    std::uint32_t mask = ~std::uint32_t {0};

    bool allows(const CollisionFilter& other) const
    {
        return (mask & other.group) != 0 && (other.mask & group) != 0;
    }
};

struct Body
{
    Shape shape;
    Placement placement;
    Vec3 velocity {};
    Vec3 angularVelocity {};
    MassProperties mass;
    Surface surface;
    CollisionFilter filter;
    // The share of its speed a body loses, per second.
    float linearDamping = 0.f;
    float angularDamping = 0.05f;
    // Moves at the velocities it is given and nothing pushes it back.
    bool kinematic = false;
    // Whether it may stop being simulated while it lies still.
    bool canSleep = true;
};

// Solid below, open on the side the normal points to.
struct Plane
{
    Vec3 point;
    Vec3 normal {0.f, 1.f, 0.f};
};

struct StaticShape
{
    std::variant<Plane, OrientedBox> shape;
    Surface surface;
    CollisionFilter filter;
};
} // namespace EACPModels::Physics
