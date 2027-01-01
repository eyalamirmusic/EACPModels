#pragma once

#include "Collision.h"
#include "Corrections.h"

namespace EACPModels::Physics
{
// One touch while its substep is solved.
struct ContactConstraint
{
    Vec3 localA;
    Vec3 localB;
    Vec3 normal;
    Surface surface;
    // For a touch that stands for a whole patch, how far from it the patch rubs
    // on average: what stops the two from turning on each other about the normal.
    float gripRadius = 0.f;
    // How deep the two were in each other before the solve.
    float predictedOverlap = 0.f;
    // How fast the two were closing before the solve: negative when parting.
    float approachSpeed = 0.f;
    // Summed up over the passes of a substep.
    float pushMultiplier = 0.f;
    float gripMultiplier = 0.f;
    float twistMultiplier = 0.f;
    // Newton seconds along the normal, once the velocities are solved.
    float impulse = 0.f;

    bool standsForPatch() const { return gripRadius > 0.f; }
};

struct ContactLimits
{
    // Slower than this nothing bounces, so that what rests stays quiet.
    float bounceSpeed = 0.25f;
    // How fast bodies that already overlapped are eased apart.
    float recoverySpeed = 2.f;
};

Surface combineSurfaces(const Surface& a, const Surface& b);

// Reads the bodies' predicted placements and their velocities before the solve.
ContactConstraint makeContact(const Touch& touch,
                              const Surface& surface,
                              const MovingBody& a,
                              const MovingBody& b);

// How deep the two are in each other now: negative when they are apart.
float overlapOf(const ContactConstraint& contact,
                const MovingBody& a,
                const MovingBody& b);

// Pushes the surfaces apart and undoes as much of this substep's slip as the
// friction can hold: all or nothing would let a body with several contacts
// creep, as the first ones solved carry less than their share of its weight.
void solveContactPosition(ContactConstraint& contact,
                          MovingBody& a,
                          MovingBody& b,
                          float seconds,
                          const ContactLimits& limits);

// The friction of a touch that stands for a patch, for once the patch's corners
// are pushed apart too: they turn the body, and what slip that leaves would add
// up to a creep, where a turn is put right by the next substep.
void holdPatch(ContactConstraint& contact,
               MovingBody& a,
               MovingBody& b,
               float seconds);

// Bounces, and slows what slip is left with the friction not yet used.
void solveContactVelocity(ContactConstraint& contact,
                          MovingBody& a,
                          MovingBody& b,
                          float seconds,
                          const ContactLimits& limits);
} // namespace EACPModels::Physics
