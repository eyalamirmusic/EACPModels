#include "Corrections.h"

namespace EACPModels::Physics
{
namespace
{
Quat turnedBy(const Quat& orientation, const Vec3& rotation)
{
    auto spin = Quat {rotation.x, rotation.y, rotation.z, 0.f} * orientation;
    return normalize(Quat {orientation.x + spin.x * 0.5f,
                           orientation.y + spin.y * 0.5f,
                           orientation.z + spin.z * 0.5f,
                           orientation.w + spin.w * 0.5f});
}

Vec3 scaleAlongBodyAxes(const Quat& orientation,
                        const Vec3& scale,
                        const Vec3& value)
{
    return orientation * (scale * (orientation.conjugate() * value));
}

float multiplierFor(float distance,
                    float inverseMass,
                    float seconds,
                    const Softness& softness)
{
    auto compliance = softness.compliance / (seconds * seconds);
    auto divisor = inverseMass + compliance;
    return divisor > 0.f ? (distance - compliance * softness.multiplier) / divisor
                         : 0.f;
}

float inverseOrZero(float value)
{
    return value > 0.f ? 1.f / value : 0.f;
}
} // namespace

void MovingBody::moveBy(const Vec3& distance)
{
    shift += distance;
    placement.position += distance;
}

void MovingBody::turnBy(const Vec3& rotation)
{
    if (rotation == Vec3 {})
        return;

    turn += rotation;
    placement.orientation = turnedBy(placement.orientation, rotation);
}

Vec3 MovingBody::applyInertia(const Vec3& worldAngularVelocity) const
{
    auto inertia = Vec3 {inverseOrZero(inverseInertia.x),
                         inverseOrZero(inverseInertia.y),
                         inverseOrZero(inverseInertia.z)};
    return scaleAlongBodyAxes(placement.orientation, inertia, worldAngularVelocity);
}

Vec3 MovingBody::applyInverseInertia(const Vec3& worldAngularImpulse) const
{
    if (inverseInertia == Vec3 {})
        return {};

    return scaleAlongBodyAxes(
        placement.orientation, inverseInertia, worldAngularImpulse);
}

Vec3 MovingBody::velocityAt(const Vec3& offset) const
{
    return velocity + cross(angularVelocity, offset);
}

Vec3 MovingBody::movementAt(const Vec3& offset) const
{
    return shift + cross(turn, offset);
}

MovingBody startMoving(const Body& body)
{
    auto moving = MovingBody {};
    moving.placement = body.placement;
    moving.velocity = body.velocity;
    moving.angularVelocity = body.angularVelocity;

    if (!body.kinematic)
    {
        auto& inertia = body.mass.inertia;
        moving.inverseMass = inverseOrZero(body.mass.mass);
        moving.inverseInertia = {inverseOrZero(inertia.x),
                                 inverseOrZero(inertia.y),
                                 inverseOrZero(inertia.z)};
    }

    return moving;
}

void predictMovement(MovingBody& body, float seconds)
{
    body.shift = {};
    body.turn = {};
    body.moveBy(body.velocity * seconds);
    body.turnBy(body.angularVelocity * seconds);
}

void deriveVelocities(MovingBody& body, float seconds)
{
    body.velocity = body.shift / seconds;
    body.angularVelocity = body.turn / seconds;
}

float inverseMassAt(const MovingBody& body,
                    const Vec3& offset,
                    const Vec3& direction)
{
    return body.inverseMass + inverseMassAbout(body, cross(offset, direction));
}

float inverseMassAbout(const MovingBody& body, const Vec3& axis)
{
    return dot(axis, body.applyInverseInertia(axis));
}

float correctPosition(MovingBody& a,
                      MovingBody& b,
                      const Offsets& offsets,
                      const Vec3& correction,
                      float seconds,
                      const Softness& softness)
{
    auto distance = length(correction);
    if (distance <= 0.f)
        return 0.f;

    auto direction = correction / distance;
    auto inverseMass = inverseMassAt(a, offsets.a, direction)
                       + inverseMassAt(b, offsets.b, direction);
    auto multiplier = multiplierFor(distance, inverseMass, seconds, softness);
    auto push = direction * multiplier;

    a.moveBy(push * a.inverseMass);
    b.moveBy(-push * b.inverseMass);
    a.turnBy(a.applyInverseInertia(cross(offsets.a, push)));
    b.turnBy(-b.applyInverseInertia(cross(offsets.b, push)));
    return multiplier;
}

float correctRotation(MovingBody& a,
                      MovingBody& b,
                      const Vec3& correction,
                      float seconds,
                      const Softness& softness)
{
    auto angle = length(correction);
    if (angle <= 0.f)
        return 0.f;

    auto axis = correction / angle;
    auto inverseMass = inverseMassAbout(a, axis) + inverseMassAbout(b, axis);
    auto multiplier = multiplierFor(angle, inverseMass, seconds, softness);
    auto twist = axis * multiplier;

    a.turnBy(a.applyInverseInertia(twist));
    b.turnBy(-b.applyInverseInertia(twist));
    return multiplier;
}

void applyImpulses(MovingBody& a,
                   MovingBody& b,
                   const Offsets& offsets,
                   const Vec3& impulse)
{
    a.velocity += impulse * a.inverseMass;
    b.velocity -= impulse * b.inverseMass;
    a.angularVelocity += a.applyInverseInertia(cross(offsets.a, impulse));
    b.angularVelocity -= b.applyInverseInertia(cross(offsets.b, impulse));
}
} // namespace EACPModels::Physics
