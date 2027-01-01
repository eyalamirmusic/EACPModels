#pragma once

#include "Body.h"

#include <numbers>

namespace EACPModels::Physics
{
// Radians. From a half turn below to a half turn above is no limit at all.
struct AngleRange
{
    // The nearest angle inside, going the shorter way round.
    float nearestTo(float angle) const;

    float lowest = -std::numbers::pi_v<float>;
    float highest = std::numbers::pi_v<float>;
};

// How far the joint frame of b may lean from that of a: its x axis stays in an
// elliptical cone this far across about y and about z, and twist is the turn
// about x that is left.
struct BallLimits
{
    float swingAboutY = std::numbers::pi_v<float>;
    float swingAboutZ = std::numbers::pi_v<float>;
    AngleRange twist;
};

// The x axes stay together and b turns about them.
struct HingeLimits
{
    AngleRange angle;
};

using JointLimits = std::variant<BallLimits, HingeLimits>;

// A spring that turns b toward an orientation, as seen from a. The target is
// where to be at the end of the next step, and velocity how fast it gets there,
// in radians a second about a's axes: a target that moves needs both to be
// followed closely. Zero stiffness and damping leave the joint limp.
struct JointDrive
{
    Quat target {};
    Vec3 velocity {};
    // Newton metres per radian, and per radian a second.
    float stiffness = 0.f;
    float damping = 0.f;
    // Pulls no harder than it would this many radians away, so that a target far
    // off is approached rather than leapt to.
    float reach = 2.f * std::numbers::pi_v<float>;
    // Never turns the joint toward the target faster than this, in radians a
    // second, however light what it turns is. A target that moves faster is
    // caught up with at a quarter of this on top of its own speed.
    float fastest = 1e6f;
};

// The joint's frame in the body's own: its position is the anchor.
struct JointEnd
{
    // noBody fixes this end to the world.
    BodyId body = noBody;
    Placement frame;
};

// Holds the two anchors together. The bodies still collide unless
// World::neverCollide says otherwise.
struct Joint
{
    JointEnd a;
    JointEnd b;
    JointLimits limits;
    JointDrive drive {};
    // How the anchor on a moves, in its own frame: it is where a.frame has it at
    // the end of the next step.
    Vec3 anchorVelocity {};
    // The share of their relative spin the two lose, per second.
    float damping = 0.f;
    // Radians per newton metre.
    float limitCompliance = 2e-5f;
};

struct JointState
{
    // How far apart the anchors are, in metres.
    float separation = 0.f;
    // Of b's joint frame in a's. A hinge's angle is its twist, and its swing how
    // far its axes are apart.
    float swingAboutY = 0.f;
    float swingAboutZ = 0.f;
    float twist = 0.f;
    // Radians past the limits.
    float overLimit = 0.f;
};

// Pulls a body to a place in the world, whatever its joints do. As with a
// drive, the target is for the end of the next step.
struct Guide
{
    Placement target;
    Vec3 velocity;
    Vec3 angularVelocity;
    // Newtons per metre, and per metre a second.
    float stiffness = 0.f;
    float damping = 0.f;
    // Newton metres per radian, and per radian a second.
    float turnStiffness = 0.f;
    float turnDamping = 0.f;
    // As a drive's, in metres and in radians.
    float reach = 1e6f;
    float turnReach = 2.f * std::numbers::pi_v<float>;
    // As a drive's, in metres and in radians a second.
    float fastest = 1e6f;
    float fastestTurn = 1e6f;
};
} // namespace EACPModels::Physics
