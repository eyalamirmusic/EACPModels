#pragma once

#include "../Maths/Bounds.h"
#include "../Model/Collision.h"

#include <variant>

namespace EACPModels::Physics
{
// Where a shape is: its centre of mass and its rotation about it.
struct Placement
{
    Vec3 position;
    Quat orientation;

    Vec3 toWorld(const Vec3& local) const { return position + orientation * local; }

    Vec3 toLocal(const Vec3& world) const
    {
        return orientation.conjugate() * (world - position);
    }

    bool operator==(const Placement&) const = default;
};

// For a matrix that moves, turns and scales evenly: without the scale, and the
// scale.
Placement placementOf(const Mat4& matrix);
float scaleOf(const Mat4& matrix);

struct Sphere
{
    float radius = 0.5f;
};

// Everything within radius of a segment that runs halfLength each way from the
// centre along the body's y axis: halfLength leaves out the round ends.
struct Capsule
{
    float radius = 0.25f;
    float halfLength = 0.5f;
};

// Centred on the body, its sides along the body's axes.
struct Box
{
    Vec3 halfExtents {0.5f, 0.5f, 0.5f};
};

using Shape = std::variant<Sphere, Capsule, Box>;

Bounds boundsOf(const Shape& shape, const Placement& placement);

// How far from its centre the shape goes along a unit vector in world space.
float reachAlong(const Shape& shape, const Quat& orientation, const Vec3& direction);

// From its centre to the point furthest from it.
float radiusOf(const Shape& shape);

// The inertia is about the body's own axes, through its centre of mass.
struct MassProperties
{
    float mass = 1.f;
    Vec3 inertia {1.f, 1.f, 1.f};
};

MassProperties massForDensity(const Shape& shape, float kilosPerCubicMetre);
MassProperties massForWeight(const Shape& shape, float kilos);

// A sphere or a capsule as the segment it is rounded from: a sphere's ends are
// the same point.
struct RoundedSegment
{
    Vec3 start;
    Vec3 end;
    float radius = 0.f;

    bool isPoint() const { return start == end; }
    Vec3 at(float amount) const { return lerp(start, end, amount); }
};

// How far along the segment is nearest to the point: outside 0 to 1 when that
// is beyond its ends.
float projectOnto(const RoundedSegment& segment, const Vec3& point);

// How far along each of two segments they are nearest to each other.
struct SegmentPair
{
    float onA = 0.f;
    float onB = 0.f;
};

SegmentPair closestBetweenSegments(const RoundedSegment& a, const RoundedSegment& b);

RoundedSegment placeRounded(const Sphere& sphere, const Placement& placement);
RoundedSegment placeRounded(const Capsule& capsule, const Placement& placement);
OrientedBox placeBox(const Box& box, const Placement& placement);
} // namespace EACPModels::Physics
