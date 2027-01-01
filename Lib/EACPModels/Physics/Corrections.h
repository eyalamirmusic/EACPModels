#pragma once

#include "Body.h"

namespace EACPModels::Physics
{
// A body while a step is solved. A substep's movement is also summed up in
// shift and turn, which its velocities come from: a difference of positions
// would lose the small movements of a body at rest to rounding.
struct MovingBody
{
    Placement placement;
    Vec3 velocity;
    Vec3 angularVelocity;
    Vec3 shift;
    Vec3 turn;
    float inverseMass = 0.f;
    Vec3 inverseInertia;

    void moveBy(const Vec3& distance);
    // Radians about world axes, small ones.
    void turnBy(const Vec3& rotation);

    Vec3 applyInertia(const Vec3& worldAngularVelocity) const;
    Vec3 applyInverseInertia(const Vec3& worldAngularImpulse) const;

    // How a point at a world space offset from the centre moves.
    Vec3 velocityAt(const Vec3& offset) const;
    Vec3 movementAt(const Vec3& offset) const;
};

// Kinematic bodies get no inverse mass.
MovingBody startMoving(const Body& body);

// Applies the velocities over a substep: the pose they predict.
void predictMovement(MovingBody& body, float seconds);
void deriveVelocities(MovingBody& body, float seconds);

// What a body answers a push along direction at offset with, or a twist about
// axis: both are unit vectors in world space.
float inverseMassAt(const MovingBody& body,
                    const Vec3& offset,
                    const Vec3& direction);
float inverseMassAbout(const MovingBody& body, const Vec3& axis);

// How soft a constraint is, in metres per newton (radians per newton metre for
// an angular one), and what it has pushed with so far this substep.
struct Softness
{
    float compliance = 0.f;
    float multiplier = 0.f;
};

// The offsets of a constraint's ends from their bodies' centres, in world
// space.
struct Offsets
{
    Vec3 a;
    Vec3 b;
};

// Moves the two ends by `correction` relative to each other, a along it and b
// against it, shared by how heavy they are. Returns the multiplier it adds,
// which over the substep's length is the impulse.
float correctPosition(MovingBody& a,
                      MovingBody& b,
                      const Offsets& offsets,
                      const Vec3& correction,
                      float seconds,
                      const Softness& softness = {});

// The same for a rotation vector: a turns along it and b against it.
float correctRotation(MovingBody& a,
                      MovingBody& b,
                      const Vec3& correction,
                      float seconds,
                      const Softness& softness = {});

// Changes velocities only: impulse on a, its opposite on b.
void applyImpulses(MovingBody& a,
                   MovingBody& b,
                   const Offsets& offsets,
                   const Vec3& impulse);
} // namespace EACPModels::Physics
