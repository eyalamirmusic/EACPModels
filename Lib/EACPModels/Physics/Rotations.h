#pragma once

#include "../Common.h"

namespace EACPModels::Physics
{
// A rotation vector points along the axis and is as long as the angle in
// radians.
Quat fromRotationVector(const Vec3& rotation);

// The shorter way round, for a unit quaternion.
Vec3 toRotationVector(const Quat& rotation);

// What to turn `from` by, about world axes, for it to become `to`.
Vec3 rotationBetween(const Quat& from, const Quat& to);

// The least turn that takes one unit vector to another.
Quat arcBetween(const Vec3& from, const Vec3& to);

// The rotation whose x axis is along x, and whose y axis is as near to nearY as
// that allows. Neither needs to be a unit vector.
Quat facingAlong(const Vec3& x, const Vec3& nearY);
} // namespace EACPModels::Physics
