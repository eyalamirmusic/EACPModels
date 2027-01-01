#include "Shape.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels::Physics
{
Placement placementOf(const Mat4& matrix)
{
    return {.position = matrix.column(3).xyz(),
            .orientation = Quat::fromMat4(matrix)};
}

float scaleOf(const Mat4& matrix)
{
    return length(matrix.column(0).xyz());
}

float projectOnto(const RoundedSegment& segment, const Vec3& point)
{
    auto along = segment.end - segment.start;
    auto squared = dot(along, along);
    return squared > 0.f ? dot(point - segment.start, along) / squared : 0.f;
}

SegmentPair closestBetweenSegments(const RoundedSegment& a, const RoundedSegment& b)
{
    constexpr auto countedParallel = 1e-6f;
    auto nearest = [](const RoundedSegment& segment, const Vec3& point)
    { return std::clamp(projectOnto(segment, point), 0.f, 1.f); };

    if (a.isPoint())
        return {0.f, nearest(b, a.start)};

    if (b.isPoint())
        return {nearest(a, b.start), 0.f};

    auto alongA = a.end - a.start;
    auto alongB = b.end - b.start;
    auto between = a.start - b.start;
    auto squaredA = dot(alongA, alongA);
    auto squaredB = dot(alongB, alongB);
    auto shared = dot(alongA, alongB);
    auto spread = squaredA * squaredB - shared * shared;

    auto onA = 0.f;
    if (spread > countedParallel * squaredA * squaredB)
        onA = std::clamp(
            (shared * dot(alongB, between) - squaredB * dot(alongA, between))
                / spread,
            0.f,
            1.f);

    auto onB = nearest(b, a.at(onA));
    return {nearest(a, b.at(onB)), onB};
}

namespace
{
constexpr auto unitBallVolume = 4.f / 3.f * std::numbers::pi_v<float>;

Bounds boundsOfRounded(const RoundedSegment& segment)
{
    auto reach = Vec3 {segment.radius, segment.radius, segment.radius};
    return {.minimum = min(segment.start, segment.end) - reach,
            .maximum = max(segment.start, segment.end) + reach};
}

MassProperties massOfSolid(const Sphere& sphere, float density)
{
    auto squared = sphere.radius * sphere.radius;
    auto mass = density * unitBallVolume * squared * sphere.radius;
    auto inertia = 0.4f * mass * squared;
    return {.mass = mass, .inertia = {inertia, inertia, inertia}};
}

MassProperties massOfSolid(const Capsule& capsule, float density)
{
    auto radius = capsule.radius;
    auto squared = radius * radius;
    auto span = 2.f * capsule.halfLength;
    auto ends = density * unitBallVolume * squared * radius;
    auto middle = density * std::numbers::pi_v<float> * squared * span;

    auto along = middle * squared * 0.5f + ends * squared * 0.4f;
    auto across =
        middle * (squared * 0.25f + span * span / 12.f)
        + ends * (squared * 0.4f + span * span * 0.25f + span * radius * 0.375f);

    return {.mass = middle + ends, .inertia = {across, along, across}};
}

MassProperties massOfSolid(const Box& box, float density)
{
    auto& half = box.halfExtents;
    auto mass = density * 8.f * half.x * half.y * half.z;
    auto squared = half * half * (mass / 3.f);
    return {.mass = mass,
            .inertia = {squared.y + squared.z,
                        squared.x + squared.z,
                        squared.x + squared.y}};
}

Bounds boundsOfSolid(const auto& rounded, const Placement& placement)
{
    return boundsOfRounded(placeRounded(rounded, placement));
}

Bounds boundsOfSolid(const Box& box, const Placement& placement)
{
    auto reach = Vec3 {};
    for (int i = 0; i < 3; ++i)
    {
        auto along = Vec3 {};
        along[i] = box.halfExtents[i];
        auto side = placement.orientation * along;
        reach += max(side, -side);
    }

    return {.minimum = placement.position - reach,
            .maximum = placement.position + reach};
}

float reachOfSolid(const Sphere& sphere, const Vec3&)
{
    return sphere.radius;
}

float reachOfSolid(const Capsule& capsule, const Vec3& direction)
{
    return capsule.radius + capsule.halfLength * std::abs(direction.y);
}

float reachOfSolid(const Box& box, const Vec3& direction)
{
    return dot(box.halfExtents, max(direction, -direction));
}

float radiusOfSolid(const Sphere& sphere)
{
    return sphere.radius;
}

float radiusOfSolid(const Capsule& capsule)
{
    return capsule.radius + capsule.halfLength;
}

float radiusOfSolid(const Box& box)
{
    return length(box.halfExtents);
}
} // namespace

RoundedSegment placeRounded(const Sphere& sphere, const Placement& placement)
{
    return {placement.position, placement.position, sphere.radius};
}

RoundedSegment placeRounded(const Capsule& capsule, const Placement& placement)
{
    auto half = placement.orientation * Vec3 {0.f, capsule.halfLength, 0.f};
    return {placement.position - half, placement.position + half, capsule.radius};
}

OrientedBox placeBox(const Box& box, const Placement& placement)
{
    return {.centre = placement.position,
            .halfExtents = box.halfExtents,
            .rotation = placement.orientation};
}

Bounds boundsOf(const Shape& shape, const Placement& placement)
{
    return std::visit(
        [&](const auto& solid) { return boundsOfSolid(solid, placement); }, shape);
}

float reachAlong(const Shape& shape, const Quat& orientation, const Vec3& direction)
{
    auto local = orientation.conjugate() * direction;
    return std::visit([&](const auto& solid) { return reachOfSolid(solid, local); },
                      shape);
}

float radiusOf(const Shape& shape)
{
    return std::visit([](const auto& solid) { return radiusOfSolid(solid); }, shape);
}

MassProperties massForDensity(const Shape& shape, float kilosPerCubicMetre)
{
    return std::visit([&](const auto& solid)
                      { return massOfSolid(solid, kilosPerCubicMetre); },
                      shape);
}

MassProperties massForWeight(const Shape& shape, float kilos)
{
    auto solid = massForDensity(shape, 1.f);
    return {.mass = kilos, .inertia = solid.inertia * (kilos / solid.mass)};
}
} // namespace EACPModels::Physics
