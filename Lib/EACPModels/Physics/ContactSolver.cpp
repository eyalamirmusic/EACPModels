#include "ContactSolver.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
Offsets offsetsOf(const ContactConstraint& contact,
                  const MovingBody& a,
                  const MovingBody& b)
{
    return {a.placement.orientation * contact.localA,
            b.placement.orientation * contact.localB};
}

float overlapOf(const ContactConstraint& contact,
                const MovingBody& a,
                const MovingBody& b,
                const Offsets& offsets)
{
    auto centres = b.placement.position - a.placement.position;
    return dot(centres + offsets.b - offsets.a, contact.normal);
}

Vec3 alongSurface(const Vec3& value, const Vec3& normal)
{
    return value - normal * dot(value, normal);
}

float inverseMassBetween(const MovingBody& a,
                         const MovingBody& b,
                         const Offsets& offsets,
                         const Vec3& direction)
{
    return inverseMassAt(a, offsets.a, direction)
           + inverseMassAt(b, offsets.b, direction);
}

Vec3 slipVelocityOf(const MovingBody& a, const MovingBody& b, const Offsets& offsets)
{
    return a.velocityAt(offsets.a) - b.velocityAt(offsets.b);
}

void holdStill(ContactConstraint& contact,
               MovingBody& a,
               MovingBody& b,
               float seconds)
{
    auto offsets = offsetsOf(contact, a, b);
    auto slip = alongSurface(a.movementAt(offsets.a) - b.movementAt(offsets.b),
                             contact.normal);
    auto distance = length(slip);
    if (distance <= 0.f)
        return;

    auto inverseMass = inverseMassBetween(a, b, offsets, slip / distance);
    auto unused = std::max(contact.surface.friction * contact.pushMultiplier
                               - contact.gripMultiplier,
                           0.f);
    auto held = std::min(unused * inverseMass / distance, 1.f);
    contact.gripMultiplier += correctPosition(a, b, offsets, slip * -held, seconds);
}

void holdFromTurning(ContactConstraint& contact,
                     MovingBody& a,
                     MovingBody& b,
                     float seconds)
{
    if (contact.gripRadius <= 0.f)
        return;

    auto turned = dot(a.turn - b.turn, contact.normal);
    auto inverseInertia =
        inverseMassAbout(a, contact.normal) + inverseMassAbout(b, contact.normal);
    auto unused = std::max(contact.surface.friction * contact.pushMultiplier
                                   * contact.gripRadius
                               - contact.twistMultiplier,
                           0.f);
    auto reach = unused * inverseInertia;
    auto held = std::clamp(turned, -reach, reach);
    contact.twistMultiplier +=
        correctRotation(a, b, contact.normal * -held, seconds);
}

// What does not bounce parts no faster than it did before the solve. Nor is it
// sped up to that again where a joint has slowed it down, which would throw a
// body at rest up in every substep.
float partingSpeedFor(const ContactConstraint& contact,
                      float parting,
                      const ContactLimits& limits)
{
    return contact.approachSpeed > limits.bounceSpeed
               ? contact.surface.restitution * contact.approachSpeed
               : std::clamp(parting, 0.f, std::max(-contact.approachSpeed, 0.f));
}

// Of the overlap there was before the substep, what is not to be eased apart in
// it: overlap that the substep itself made is always undone.
float overlapLeftForLater(const ContactConstraint& contact,
                          float seconds,
                          const ContactLimits& limits)
{
    auto closed = std::max(contact.approachSpeed, 0.f) * seconds;
    auto before = contact.predictedOverlap - closed;
    return std::max(before - limits.recoverySpeed * seconds, 0.f);
}

void bounce(ContactConstraint& contact,
            MovingBody& a,
            MovingBody& b,
            const Offsets& offsets,
            float pushed,
            const ContactLimits& limits)
{
    auto parting = dot(slipVelocityOf(a, b, offsets), contact.normal);
    auto wanted = partingSpeedFor(contact, parting, limits) - parting;
    auto impulse = wanted / inverseMassBetween(a, b, offsets, contact.normal);
    auto neverPulling = std::max(impulse, -pushed);

    applyImpulses(a, b, offsets, contact.normal * neverPulling);
    contact.impulse = pushed + neverPulling;
}

void rub(const ContactConstraint& contact,
         MovingBody& a,
         MovingBody& b,
         const Offsets& offsets,
         float gripped)
{
    auto slip = alongSurface(slipVelocityOf(a, b, offsets), contact.normal);
    auto speed = length(slip);
    auto available = contact.surface.friction * contact.impulse - gripped;
    if (speed <= 0.f || available <= 0.f)
        return;

    auto direction = slip / speed;
    auto stopping = speed / inverseMassBetween(a, b, offsets, direction);
    applyImpulses(a, b, offsets, -direction * std::min(available, stopping));
}

void rubAgainstTurning(const ContactConstraint& contact,
                       MovingBody& a,
                       MovingBody& b,
                       float gripped)
{
    if (contact.gripRadius <= 0.f)
        return;

    auto inverseInertia =
        inverseMassAbout(a, contact.normal) + inverseMassAbout(b, contact.normal);
    auto available =
        contact.surface.friction * contact.impulse * contact.gripRadius - gripped;
    if (available <= 0.f || inverseInertia <= 0.f)
        return;

    auto speed = dot(a.angularVelocity - b.angularVelocity, contact.normal);
    auto stopping = std::clamp(speed / inverseInertia, -available, available);
    a.angularVelocity -= a.applyInverseInertia(contact.normal * stopping);
    b.angularVelocity += b.applyInverseInertia(contact.normal * stopping);
}
} // namespace

Surface combineSurfaces(const Surface& a, const Surface& b)
{
    return {.friction = std::sqrt(a.friction * b.friction),
            .restitution = std::max(a.restitution, b.restitution)};
}

ContactConstraint makeContact(const Touch& touch,
                              const Surface& surface,
                              const MovingBody& a,
                              const MovingBody& b)
{
    auto offsets =
        Offsets {touch.onA - a.placement.position, touch.onB - b.placement.position};
    return {.localA = a.placement.orientation.conjugate() * offsets.a,
            .localB = b.placement.orientation.conjugate() * offsets.b,
            .normal = touch.normal,
            .surface = surface,
            .predictedOverlap = dot(touch.onB - touch.onA, touch.normal),
            .approachSpeed = -dot(slipVelocityOf(a, b, offsets), touch.normal)};
}

float overlapOf(const ContactConstraint& contact,
                const MovingBody& a,
                const MovingBody& b)
{
    return overlapOf(contact, a, b, offsetsOf(contact, a, b));
}

void solveContactPosition(ContactConstraint& contact,
                          MovingBody& a,
                          MovingBody& b,
                          float seconds,
                          const ContactLimits& limits)
{
    auto offsets = offsetsOf(contact, a, b);
    auto excess = overlapOf(contact, a, b, offsets)
                  - overlapLeftForLater(contact, seconds, limits);
    if (excess <= 0.f)
        return;

    auto push = contact.normal * excess;
    contact.pushMultiplier += correctPosition(a, b, offsets, push, seconds);

    if (!contact.standsForPatch())
        holdStill(contact, a, b, seconds);
}

void holdPatch(ContactConstraint& contact,
               MovingBody& a,
               MovingBody& b,
               float seconds)
{
    if (contact.pushMultiplier <= 0.f)
        return;

    holdStill(contact, a, b, seconds);
    holdFromTurning(contact, a, b, seconds);
}

void solveContactVelocity(ContactConstraint& contact,
                          MovingBody& a,
                          MovingBody& b,
                          float seconds,
                          const ContactLimits& limits)
{
    if (contact.pushMultiplier <= 0.f)
        return;

    auto offsets = offsetsOf(contact, a, b);
    bounce(contact, a, b, offsets, contact.pushMultiplier / seconds, limits);
    rub(contact, a, b, offsets, contact.gripMultiplier / seconds);
    rubAgainstTurning(contact, a, b, contact.twistMultiplier / seconds);
}
} // namespace EACPModels::Physics
