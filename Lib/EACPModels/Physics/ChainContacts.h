#pragma once

#include "Shape.h"

namespace EACPModels::Physics
{
// A capsule on its way from one place to another within a step.
struct MovingCapsule
{
    RoundedSegment at(float amount) const;
    // Of a point that far along it, in metres a step.
    Vec3 travelAt(float along) const;

    RoundedSegment from;
    RoundedSegment to;
};

// One straight bone of a hanging chain, that can only turn about its start.
struct ChainLink
{
    Vec3 tip() const { return start + direction * length; }

    Vec3 start;
    Vec3 direction {0.f, -1.f, 0.f};
    float length = 0.f;
    // How near its middle line a capsule's surface may come. Below zero is
    // under that surface.
    float clearance = 0.f;
    // For a panel rather than a cord: the side that faces away from the body,
    // across the link. Capsules within halfWidth of it either way push it out
    // to that side, and no other.
    bool isPanel = false;
    Vec3 outward;
    float halfWidth = 0.f;
};

// What pushed a link the furthest.
struct ChainContact
{
    Vec3 normal;
    // Of the surface, in metres a step.
    Vec3 travel;
    // In metres, at the link's tip. 0 is no contact.
    float push = 0.f;
};

// Moves both ends of the link out of the capsules, the nearer one more, and does
// not mind its length.
void pushClear(ChainLink& link, Span<const MovingCapsule> capsules, float amount);

// Turns the link by the least it takes to be clear of the capsules, as they are
// `amount` of the way through the step, and for its tip to be off the ground.
// What its start is already inside of only pushes at the tip.
ChainContact turnClear(ChainLink& link,
                       Span<const MovingCapsule> capsules,
                       float amount,
                       float groundHeight);
} // namespace EACPModels::Physics
