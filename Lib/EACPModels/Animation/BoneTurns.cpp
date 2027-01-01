#include "BoneTurns.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
Vec3 withoutPartAlong(const Vec3& vector, const Vec3& unit)
{
    return vector - unit * dot(vector, unit);
}

Vec3 anyAcross(const Vec3& unit)
{
    auto axis =
        std::abs(unit.y) < 0.9f ? Vec3 {0.f, 1.f, 0.f} : Vec3 {1.f, 0.f, 0.f};
    return normalize(cross(unit, axis));
}

float angleAbout(const Vec3& axis, const Vec3& from, const Vec3& to)
{
    return std::atan2(dot(cross(from, to), axis), dot(from, to));
}
} // namespace

Vec3 acrossOr(const Vec3& wanted, const Vec3& unit)
{
    constexpr auto shortest = 1e-5f;
    auto across = withoutPartAlong(wanted, unit);
    return length(across) > shortest ? normalize(across) : anyAcross(unit);
}

Quat turnBetween(const Vec3& fromAlong,
                 const Vec3& fromAcross,
                 const Vec3& toAlong,
                 const Vec3& toAcross)
{
    auto axis = acrossOr(cross(fromAlong, toAlong), fromAlong);
    auto swing = Quat::fromAxisAngle(axis, angleAbout(axis, fromAlong, toAlong));
    auto swung = acrossOr(swing * fromAcross, toAlong);
    auto twist = Quat::fromAxisAngle(toAlong, angleAbout(toAlong, swung, toAcross));
    return twist * swing;
}

Quat turnOnto(const Vec3& from, const Vec3& to)
{
    constexpr auto allButOpposite = -0.99999f;

    auto start = normalize(from);
    auto end = normalize(to);

    if (dot(start, end) < allButOpposite)
        return Quat::fromAxisAngle(anyAcross(start), eacp::Maths::pi);

    auto axis = cross(start, end);
    return Quat::fromAxisAngle(axis, std::atan2(length(axis), dot(start, end)));
}

Quat partOf(const Quat& turn, float share)
{
    auto side = turn.w < 0.f ? -1.f : 1.f;
    auto axis = turn.xyz() * side;
    auto angle = 2.f * std::atan2(length(axis), turn.w * side);
    return Quat::fromAxisAngle(axis, angle * share);
}

float headingOf(const Quat& turn)
{
    return nearestAngle(2.f * std::atan2(turn.y, turn.w));
}

Quat turnedToHeading(float heading)
{
    return Quat::fromAxisAngle({0.f, 1.f, 0.f}, heading);
}

float nearestAngle(float angle)
{
    return std::remainder(angle, 2.f * eacp::Maths::pi);
}

float easedThrough(float share)
{
    auto within = std::clamp(share, 0.f, 1.f);
    return within * within * (3.f - 2.f * within);
}
} // namespace EACPModels
