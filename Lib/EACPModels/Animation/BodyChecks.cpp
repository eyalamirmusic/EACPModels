#include "BodyChecks.h"

#include "Hierarchy.h"

#include "../Physics/Rotations.h"

#include <algorithm>

namespace EACPModels
{
namespace
{
void keepDeeper(std::optional<PartOverlap>& deepest, const PartOverlap& found)
{
    if (!deepest || found.depth > deepest->depth)
        deepest = found;
}

bool isAmong(Span<const PartPair> pairs, int part, int otherPart)
{
    return std::any_of(pairs.begin(),
                       pairs.end(),
                       [&](const PartPair& pair)
                       {
                           return (pair.part == part && pair.otherPart == otherPart)
                                  || (pair.part == otherPart
                                      && pair.otherPart == part);
                       });
}

Vector<Vec3> placesOf(const Model& model, const Pose& pose)
{
    auto places = Vector<Vec3> {};

    for (const auto& world: worldMatrices(model, pose))
        places.add(transformPoint(world, {}));

    return places;
}

// A pose may leave out the last nodes, which are then at rest.
Quat rotationIn(const Model& model, const Pose& pose, int node)
{
    return node < pose.locals.size() ? pose.locals[node].rotation
                                     : model.nodes[node].local.rotation;
}

float angleBetween(const Quat& from, const Quat& to)
{
    return from == to ? 0.f : length(Physics::rotationBetween(from, to));
}

void widenSeam(PoseSeam& seam, int node, float distance, float angle)
{
    if (distance > seam.distance)
    {
        seam.distance = distance;
        seam.movedNode = node;
    }

    if (angle > seam.angle)
    {
        seam.angle = angle;
        seam.turnedNode = node;
    }
}
} // namespace

float overlapDepth(const Physics::RoundedSegment& a,
                   const Physics::RoundedSegment& b)
{
    auto nearest = Physics::closestBetweenSegments(a, b);
    return a.radius + b.radius - length(a.at(nearest.onA) - b.at(nearest.onB));
}

std::optional<PartOverlap> deepestOverlap(BodyParts body, BodyParts other)
{
    auto deepest = std::optional<PartOverlap> {};

    for (int i = 0; i < static_cast<int>(body.size()); ++i)
        for (int j = 0; j < static_cast<int>(other.size()); ++j)
            keepDeeper(deepest, {i, j, overlapDepth(body[i], other[j])});

    return deepest;
}

std::optional<PartOverlap> deepestOverlapWithin(BodyParts body,
                                                Span<const PartPair> alwaysTouching)
{
    auto deepest = std::optional<PartOverlap> {};
    auto count = static_cast<int>(body.size());

    for (int i = 0; i < count; ++i)
        for (int j = i + 1; j < count; ++j)
            if (!isAmong(alwaysTouching, i, j))
                keepDeeper(deepest, {i, j, overlapDepth(body[i], body[j])});

    return deepest;
}

void WorstOverlap::watch(const std::optional<PartOverlap>& overlap, double time)
{
    if (overlap && (!worst || overlap->depth > worst->overlap.depth))
        worst = TimedOverlap {.overlap = *overlap, .time = time};
}

float clearanceOf(const Physics::RoundedSegment& part, const GroundHeight& ground)
{
    auto heightOf = [&](const Vec3& end) { return end.y - ground(end); };
    return std::min(heightOf(part.start), heightOf(part.end)) - part.radius;
}

std::optional<GroundClearance> lowestClearance(BodyParts body,
                                               const GroundHeight& ground)
{
    auto lowest = std::optional<GroundClearance> {};

    for (int i = 0; i < static_cast<int>(body.size()); ++i)
    {
        auto height = clearanceOf(body[i], ground);

        if (!lowest || height < lowest->height)
            lowest = GroundClearance {.part = i, .height = height};
    }

    return lowest;
}

LargestMove largestMove(Span<const Vec3> from, Span<const Vec3> to)
{
    auto largest = LargestMove {};
    auto count = static_cast<int>(std::min(from.size(), to.size()));

    for (int i = 0; i < count; ++i)
    {
        auto distance = length(to[i] - from[i]);

        if (distance > largest.distance)
            largest = {.index = i, .distance = distance};
    }

    return largest;
}

PoseSeam seamBetween(const Model& model,
                     const Pose& before,
                     const Pose& after,
                     Span<const int> nodes)
{
    auto placesBefore = placesOf(model, before);
    auto placesAfter = placesOf(model, after);
    auto seam = PoseSeam {};

    auto compare = [&](int node)
    {
        widenSeam(seam,
                  node,
                  length(placesAfter[node] - placesBefore[node]),
                  angleBetween(rotationIn(model, before, node),
                               rotationIn(model, after, node)));
    };

    if (nodes.empty())
        for (int node = 0; node < model.nodes.size(); ++node)
            compare(node);
    else
        for (auto node: nodes)
            compare(node);

    return seam;
}
} // namespace EACPModels
