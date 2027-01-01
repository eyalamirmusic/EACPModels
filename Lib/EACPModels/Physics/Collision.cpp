#include "BoxCollision.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
constexpr auto shortestAxis = 1e-6f;
constexpr auto sineCountedParallel = 0.1f;
constexpr auto cosineCountedFace = 0.999f;
constexpr auto searchSteps = 24;

bool areNearlyParallel(const RoundedSegment& a, const RoundedSegment& b)
{
    if (a.isPoint() || b.isPoint())
        return false;

    auto sine =
        length(cross(normalize(a.end - a.start), normalize(b.end - b.start)));
    return sine < sineCountedParallel;
}

struct RoundedPair
{
    const RoundedSegment& a;
    const RoundedSegment& b;
    float margin = 0.f;
    Vector<Touch>& touches;

    void addBetween(const SegmentPair& amounts) const
    {
        auto pointA = a.at(amounts.onA);
        auto pointB = b.at(amounts.onB);
        auto apart = pointA - pointB;
        auto distance = length(apart);

        if (distance > a.radius + b.radius + margin)
            return;

        auto normal = distance > shortestAxis ? apart / distance : normalInside();
        touches.add(
            {pointA - normal * a.radius, pointB + normal * b.radius, normal});
    }

    Vec3 normalInside() const
    {
        auto across = normalize(cross(a.end - a.start, b.end - b.start));
        return across == Vec3 {} ? Vec3 {0.f, 1.f, 0.f} : across;
    }

    void addOverlapEnds() const
    {
        for (auto onA: {0.f, 1.f})
        {
            auto onB = projectOnto(b, a.at(onA));
            if (onB >= 0.f && onB <= 1.f)
                addBetween({onA, onB});
        }

        for (auto onB: {0.f, 1.f})
        {
            auto onA = projectOnto(a, b.at(onB));
            if (onA > 0.f && onA < 1.f)
                addBetween({onA, onB});
        }
    }
};

void touchRounded(const RoundedSegment& a,
                  const RoundedSegment& b,
                  float margin,
                  Vector<Touch>& touches)
{
    auto pair = RoundedPair {a, b, margin, touches};

    if (areNearlyParallel(a, b))
        pair.addOverlapEnds();

    pair.addBetween(closestBetweenSegments(a, b));
}

void touchPlaneAt(const Vec3& centre,
                  float radius,
                  const Plane& plane,
                  float margin,
                  Vector<Touch>& touches)
{
    auto gap = dot(centre - plane.point, plane.normal) - radius;
    if (gap > margin)
        return;

    auto lowest = centre - plane.normal * radius;
    touches.add({lowest, lowest - plane.normal * gap, plane.normal});
}

// The way out of a box from a point, inside it or out, about the box's centre
// and along its axes. The distance is negative inside. faceAxis is -1 where the
// nearest feature is an edge or a corner.
struct WayOut
{
    float distance = 0.f;
    Vec3 normal;
    int faceAxis = -1;
};

int largestAxis(const Vec3& value)
{
    auto axis = value.x >= value.y ? 0 : 1;
    return value[axis] >= value.z ? axis : 2;
}

WayOut wayOutOfBox(const Vec3& point, const Vec3& halfExtents)
{
    auto beyond = max(point, -point) - halfExtents;
    auto outside = max(beyond, Vec3 {});
    auto distance = length(outside);
    auto axis = largestAxis(beyond);

    if (distance <= shortestAxis || outside[axis] > distance * cosineCountedFace)
    {
        auto normal = Vec3 {};
        normal[axis] = point[axis] < 0.f ? -1.f : 1.f;
        return {beyond[axis], normal, axis};
    }

    auto normal = outside / distance;
    for (int i = 0; i < 3; ++i)
        normal[i] = std::copysign(normal[i], point[i]);

    return {distance, normal, -1};
}

// The distance to a box is convex along a line, so thirds close in on the least.
float closestToBox(const RoundedSegment& segment, const Vec3& halfExtents)
{
    auto low = 0.f;
    auto high = 1.f;

    for (int i = 0; i < searchSteps; ++i)
    {
        auto third = (high - low) / 3.f;
        auto before = wayOutOfBox(segment.at(low + third), halfExtents).distance;
        auto after = wayOutOfBox(segment.at(high - third), halfExtents).distance;

        if (before < after)
            high -= third;
        else
            low += third;
    }

    return (low + high) * 0.5f;
}

struct Stretch
{
    float from = 0.f;
    float to = 1.f;

    void clipTo(float start, float end, float limit)
    {
        auto along = end - start;
        if (std::abs(along) < shortestAxis)
            return;

        auto one = (-limit - start) / along;
        auto other = (limit - start) / along;
        from = std::max(from, std::min(one, other));
        to = std::min(to, std::max(one, other));
    }
};

Stretch stretchOverFace(const RoundedSegment& segment,
                        const Vec3& halfExtents,
                        int faceAxis)
{
    auto stretch = Stretch {};
    for (int axis = 0; axis < 3; ++axis)
        if (axis != faceAxis)
            stretch.clipTo(
                segment.start[axis], segment.end[axis], halfExtents[axis]);

    return stretch;
}

struct BoxTouches
{
    const RoundedSegment& segment;
    const Vec3& halfExtents;
    const Placement& boxPlacement;
    float margin = 0.f;
    Vector<Touch>& touches;

    void add(const Vec3& centre, float distance, const Vec3& normal) const
    {
        if (distance > segment.radius + margin)
            return;

        touches.add({boxPlacement.toWorld(centre - normal * segment.radius),
                     boxPlacement.toWorld(centre - normal * distance),
                     boxPlacement.orientation * normal});
    }

    void addOverFace(float amount, const WayOut& closest) const
    {
        auto centre = segment.at(amount);
        auto distance = dot(centre, closest.normal) - halfExtents[closest.faceAxis];
        add(centre, distance, closest.normal);
    }

    void addAll() const
    {
        auto amount = segment.isPoint() ? 0.f : closestToBox(segment, halfExtents);
        auto closest = wayOutOfBox(segment.at(amount), halfExtents);

        if (segment.isPoint() || closest.faceAxis < 0)
            return add(segment.at(amount), closest.distance, closest.normal);

        auto stretch = stretchOverFace(segment, halfExtents, closest.faceAxis);
        if (stretch.from >= stretch.to)
            return addOverFace(amount, closest);

        addOverFace(stretch.from, closest);
        addOverFace(stretch.to, closest);
    }
};

RoundedSegment placeSolid(const auto& rounded, const Placement& placement)
{
    return placeRounded(rounded, placement);
}

OrientedBox placeSolid(const Box& box, const Placement& placement)
{
    return placeBox(box, placement);
}

void touchSolids(const RoundedSegment& a,
                 const RoundedSegment& b,
                 float margin,
                 Vector<Touch>& touches)
{
    touchRounded(a, b, margin, touches);
}

void touchSolids(const RoundedSegment& a,
                 const OrientedBox& b,
                 float margin,
                 Vector<Touch>& touches)
{
    auto boxPlacement = Placement {b.centre, b.rotation};
    auto segment = RoundedSegment {
        boxPlacement.toLocal(a.start), boxPlacement.toLocal(a.end), a.radius};
    BoxTouches {segment, b.halfExtents, boxPlacement, margin, touches}.addAll();
}

void touchSolids(const OrientedBox& a,
                 const RoundedSegment& b,
                 float margin,
                 Vector<Touch>& touches)
{
    auto known = touches.size();
    touchSolids(b, a, margin, touches);

    for (int i = known; i < touches.size(); ++i)
        touches[i] = {touches[i].onB, touches[i].onA, -touches[i].normal};
}

void touchSolids(const OrientedBox& a,
                 const OrientedBox& b,
                 float margin,
                 Vector<Touch>& touches)
{
    findTouches(a, b, margin, touches);
}

void touchPlane(const RoundedSegment& segment,
                const Plane& plane,
                float margin,
                Vector<Touch>& touches)
{
    touchPlaneAt(segment.start, segment.radius, plane, margin, touches);

    if (!segment.isPoint())
        touchPlaneAt(segment.end, segment.radius, plane, margin, touches);
}

void touchPlane(const OrientedBox& box,
                const Plane& plane,
                float margin,
                Vector<Touch>& touches)
{
    for (int i = 0; i < 8; ++i)
        touchPlaneAt(box.corner(i), 0.f, plane, margin, touches);
}
} // namespace

void findTouches(const Shape& a,
                 const Placement& placementA,
                 const Shape& b,
                 const Placement& placementB,
                 float margin,
                 Vector<Touch>& touches)
{
    std::visit(
        [&](const auto& solidA, const auto& solidB)
        {
            touchSolids(placeSolid(solidA, placementA),
                        placeSolid(solidB, placementB),
                        margin,
                        touches);
        },
        a,
        b);
}

void findTouches(const Shape& a,
                 const Placement& placementA,
                 const Plane& plane,
                 float margin,
                 Vector<Touch>& touches)
{
    std::visit(
        [&](const auto& solid)
        { touchPlane(placeSolid(solid, placementA), plane, margin, touches); },
        a);
}

void findTouches(const Shape& a,
                 const Placement& placementA,
                 const OrientedBox& box,
                 float margin,
                 Vector<Touch>& touches)
{
    std::visit([&](const auto& solid)
               { touchSolids(placeSolid(solid, placementA), box, margin, touches); },
               a);
}
} // namespace EACPModels::Physics
