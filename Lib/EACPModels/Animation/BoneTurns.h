#pragma once

#include "../Common.h"

namespace EACPModels
{
// The part of the wanted direction square to the unit one, of length 1; any
// direction square to it if there is none.
Vec3 acrossOr(const Vec3& wanted, const Vec3& unit);

// The turn that lays one pair of perpendicular directions over another.
Quat turnBetween(const Vec3& fromAlong,
                 const Vec3& fromAcross,
                 const Vec3& toAlong,
                 const Vec3& toAcross);

// The shortest turn from one direction to the other.
Quat turnOnto(const Vec3& from, const Vec3& to);

// That share of a turn, the short way round.
Quat partOf(const Quat& turn, float share);

// About y, 0 for +z, from -pi to pi: how far the turn faces round, however much
// it is also pitched or rolled.
float headingOf(const Quat& turn);
Quat turnedToHeading(float heading);

// The same angle from -pi to pi.
float nearestAngle(float angle);

// From 0 to 1 as the share does, starting and arriving at rest.
float easedThrough(float share);
} // namespace EACPModels
