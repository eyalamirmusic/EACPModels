#include "BoxCollision.h"

#include <cmath>
#include <optional>

namespace EACPModels::Physics
{
namespace
{
// Boxes whose edges are nearer to parallel than this meet at a face.
constexpr auto leastEdgeSineSquared = 1e-4f;

// How much deeper another way in has to be taken for, in metres, to win over a
// face of the first box: what rests would else change its mind all the time.
constexpr auto otherFacePenalty = 1e-4f;
constexpr auto edgePenalty = 5e-4f;

struct PlacedBox
{
    explicit PlacedBox(const OrientedBox& box)
        : centre(box.centre)
        , half(box.halfExtents)
        , axes {box.rotation * Vec3 {1.f, 0.f, 0.f},
                box.rotation * Vec3 {0.f, 1.f, 0.f},
                box.rotation * Vec3 {0.f, 0.f, 1.f}}
    {
    }

    float reachAlong(const Vec3& direction) const
    {
        return half.x * std::abs(dot(axes[0], direction))
               + half.y * std::abs(dot(axes[1], direction))
               + half.z * std::abs(dot(axes[2], direction));
    }

    Vec3 sideToward(int axis, const Vec3& direction) const
    {
        auto extent = dot(axes[axis], direction) < 0.f ? -half[axis] : half[axis];
        return axes[axis] * extent;
    }

    Vec3 edgeCentreToward(int edgeAxis, const Vec3& direction) const
    {
        return centre + sideToward((edgeAxis + 1) % 3, direction)
               + sideToward((edgeAxis + 2) % 3, direction);
    }

    int axisNearest(const Vec3& direction) const
    {
        auto nearest = 0;
        for (int i = 1; i < 3; ++i)
            if (std::abs(dot(axes[i], direction))
                > std::abs(dot(axes[nearest], direction)))
                nearest = i;

        return nearest;
    }

    Vec3 centre;
    Vec3 half;
    Array<Vec3, 3> axes;
};

// The way to part two boxes with the least movement. The normal points from b to
// a. A face is named by the axis of the box it is on, an edge pair by both.
struct Separation
{
    float gap = 0.f;
    Vec3 normal;
    int axisOfA = -1;
    int axisOfB = -1;
    float penalty = 0.f;

    bool isBetweenEdges() const { return axisOfA >= 0 && axisOfB >= 0; }
};

struct SeparationSearch
{
    const PlacedBox& a;
    const PlacedBox& b;
    float margin = 0.f;
    std::optional<Separation> best {};

    bool isApartAlong(const Vec3& axis, int axisOfA, int axisOfB, float penalty)
    {
        auto distance = dot(a.centre - b.centre, axis);
        auto gap = std::abs(distance) - a.reachAlong(axis) - b.reachAlong(axis);

        if (gap > margin)
            return true;

        if (!best || gap - penalty > best->gap - best->penalty)
            best = Separation {
                gap, distance < 0.f ? -axis : axis, axisOfA, axisOfB, penalty};

        return false;
    }

    bool isApartAlongFaces()
    {
        for (int i = 0; i < 3; ++i)
            if (isApartAlong(a.axes[i], i, -1, 0.f))
                return true;

        for (int i = 0; i < 3; ++i)
            if (isApartAlong(b.axes[i], -1, i, otherFacePenalty))
                return true;

        return false;
    }

    bool isApartAlongEdges()
    {
        for (int i = 0; i < 3; ++i)
        {
            for (int j = 0; j < 3; ++j)
            {
                auto across = cross(a.axes[i], b.axes[j]);
                auto squared = dot(across, across);
                if (squared > leastEdgeSineSquared
                    && isApartAlong(across / std::sqrt(squared), i, j, edgePenalty))
                    return true;
            }
        }

        return false;
    }

    std::optional<Separation> run()
    {
        if (isApartAlongFaces() || isApartAlongEdges())
            return std::nullopt;

        return best;
    }
};

struct Polygon
{
    static constexpr auto mostCorners = 8;

    void add(const Vec3& corner)
    {
        if (size < mostCorners)
            corners[size++] = corner;
    }

    // Keeps what is no further than limit along direction.
    Polygon clipped(const Vec3& direction, float limit) const
    {
        auto kept = Polygon {};
        for (int i = 0; i < size; ++i)
        {
            auto& from = corners[i];
            auto& to = corners[(i + 1) % size];
            auto before = dot(from, direction) - limit;
            auto after = dot(to, direction) - limit;

            if (before <= 0.f)
                kept.add(from);

            if ((before < 0.f && after > 0.f) || (before > 0.f && after < 0.f))
                kept.add(lerp(from, to, before / (before - after)));
        }
        return kept;
    }

    Array<Vec3, mostCorners> corners {};
    int size = 0;
};

// About the reference box's centre.
Polygon faceMeeting(const PlacedBox& reference,
                    const PlacedBox& other,
                    const Vec3& outward)
{
    auto axis = other.axisNearest(outward);
    auto u = (axis + 1) % 3;
    auto v = (axis + 2) % 3;
    auto alongU = other.axes[u] * other.half[u];
    auto alongV = other.axes[v] * other.half[v];
    auto middle = other.centre + other.sideToward(axis, -outward) - reference.centre;

    auto face = Polygon {};
    face.add(middle - alongU - alongV);
    face.add(middle + alongU - alongV);
    face.add(middle + alongU + alongV);
    face.add(middle - alongU + alongV);
    return face;
}

struct BoxPair
{
    const PlacedBox& a;
    const PlacedBox& b;
    float margin = 0.f;
    Vector<Touch>& touches;

    void addFace(const Separation& separation) const
    {
        auto referenceIsA = separation.axisOfA >= 0;
        auto& reference = referenceIsA ? a : b;
        auto& other = referenceIsA ? b : a;
        auto axis = referenceIsA ? separation.axisOfA : separation.axisOfB;
        auto outward = referenceIsA ? -separation.normal : separation.normal;

        auto patch = faceMeeting(reference, other, outward);
        for (int side = 0; side < 3; ++side)
        {
            if (side == axis)
                continue;

            patch = patch.clipped(reference.axes[side], reference.half[side]);
            patch = patch.clipped(-reference.axes[side], reference.half[side]);
        }

        for (int i = 0; i < patch.size; ++i)
        {
            auto gap = dot(patch.corners[i], outward) - reference.half[axis];
            if (gap > margin)
                continue;

            auto onOther = reference.centre + patch.corners[i];
            auto onReference = onOther - outward * gap;
            touches.add({referenceIsA ? onReference : onOther,
                         referenceIsA ? onOther : onReference,
                         separation.normal});
        }
    }

    void addEdges(const Separation& separation) const
    {
        auto& alongA = a.axes[separation.axisOfA];
        auto& alongB = b.axes[separation.axisOfB];
        auto middleA = a.edgeCentreToward(separation.axisOfA, -separation.normal);
        auto middleB = b.edgeCentreToward(separation.axisOfB, separation.normal);

        auto between = middleB - middleA;
        auto shared = dot(alongA, alongB);
        auto spread = 1.f - shared * shared;
        auto towardA = dot(between, alongA);
        auto towardB = dot(between, alongB);
        auto onA = middleA + alongA * ((towardA - shared * towardB) / spread);
        auto onB = middleB + alongB * ((shared * towardA - towardB) / spread);
        touches.add({onA, onB, separation.normal});
    }
};
} // namespace

void findTouches(const OrientedBox& a,
                 const OrientedBox& b,
                 float margin,
                 Vector<Touch>& touches)
{
    auto placedA = PlacedBox {a};
    auto placedB = PlacedBox {b};
    auto separation = SeparationSearch {placedA, placedB, margin}.run();
    if (!separation)
        return;

    auto pair = BoxPair {placedA, placedB, margin, touches};
    if (separation->isBetweenEdges())
        pair.addEdges(*separation);
    else
        pair.addFace(*separation);
}
} // namespace EACPModels::Physics
