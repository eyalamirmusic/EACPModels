#pragma once

#include "Corrections.h"
#include "Joint.h"

namespace EACPModels::Physics
{
// `remaining` is how much of the step is left after this substep: the drives'
// and guides' targets are for the end of it. `limitSlack` is how far past its
// limits the joint may still be, in radians.
void solveJointPosition(const Joint& joint,
                        MovingBody& a,
                        MovingBody& b,
                        float seconds,
                        float remaining,
                        float limitSlack);
// The same without the drive, for going over the joint again in a substep.
void tightenJoint(const Joint& joint,
                  MovingBody& a,
                  MovingBody& b,
                  float seconds,
                  float remaining,
                  float limitSlack);
void solveJointVelocity(const Joint& joint,
                        MovingBody& a,
                        MovingBody& b,
                        float seconds);

void solveGuidePosition(const Guide& guide,
                        MovingBody& body,
                        float seconds,
                        float remaining);
// `fixed` is a body that never moves.
void solveGuideVelocity(const Guide& guide,
                        MovingBody& body,
                        MovingBody& fixed,
                        float seconds);

// The angles a joint's limits are about, x being its twist and y and z its
// swings, for a rotation of b as seen from a, and the way back. Halfway between
// two sets of angles inside the limits is inside them too.
Vec3 jointAnglesOf(const Joint& joint, const Quat& bInA);
Quat turnedToAngles(const Joint& joint, const Vec3& angles);

JointState measureJoint(const Joint& joint, const Placement& a, const Placement& b);
} // namespace EACPModels::Physics
