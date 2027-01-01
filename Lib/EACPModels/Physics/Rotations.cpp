#include "Rotations.h"

#include <cmath>
#include <numbers>

namespace EACPModels::Physics
{
namespace
{
Vec3 somethingAcross(const Vec3& direction)
{
    auto leastAligned =
        std::abs(direction.x) < 0.6f ? Vec3 {1.f, 0.f, 0.f} : Vec3 {0.f, 1.f, 0.f};
    return normalize(cross(direction, leastAligned));
}
} // namespace

Quat fromRotationVector(const Vec3& rotation)
{
    return Quat::fromAxisAngle(rotation, length(rotation));
}

Vec3 toRotationVector(const Quat& rotation)
{
    auto shorter = rotation.w < 0.f ? -rotation.xyz() : rotation.xyz();
    auto sine = length(shorter);
    if (sine <= 0.f)
        return {};

    return shorter * (2.f * std::atan2(sine, std::abs(rotation.w)) / sine);
}

Vec3 rotationBetween(const Quat& from, const Quat& to)
{
    return toRotationVector(to * from.conjugate());
}

Quat arcBetween(const Vec3& from, const Vec3& to)
{
    constexpr auto nearlyOpposite = 1e-5f;
    auto halfway = 1.f + dot(from, to);
    if (halfway < nearlyOpposite)
        return Quat::fromAxisAngle(somethingAcross(from), std::numbers::pi_v<float>);

    auto axis = cross(from, to);
    return normalize(Quat {axis.x, axis.y, axis.z, halfway});
}

Quat facingAlong(const Vec3& x, const Vec3& nearY)
{
    constexpr auto nearlyParallel = 1e-4f;
    auto along = normalize(x);
    auto across = cross(along, nearY);
    if (length(across) <= nearlyParallel * length(nearY))
        across = somethingAcross(along);

    auto z = normalize(across);
    auto y = cross(z, along);
    auto basis = Mat4 {};
    basis.setColumn(0, {along.x, along.y, along.z, 0.f});
    basis.setColumn(1, {y.x, y.y, y.z, 0.f});
    basis.setColumn(2, {z.x, z.y, z.z, 0.f});
    return Quat::fromMat4(basis);
}
} // namespace EACPModels::Physics
