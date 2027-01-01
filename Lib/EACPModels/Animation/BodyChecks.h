#pragma once

#include "HeldFeet.h"
#include "Pose.h"

#include "../Physics/Shape.h"

#include <optional>

namespace EACPModels
{
// Checks of any body, whose parts are capsules in the world, in metres with y up.
// What they find names a part by its index.
using BodyParts = Span<const Physics::RoundedSegment>;

// Below zero when the two are apart, by how far.
float overlapDepth(const Physics::RoundedSegment& a,
                   const Physics::RoundedSegment& b);

struct PartOverlap
{
    int part = 0;
    int otherPart = 0;
    // How far one would have to move to only touch the other. Below zero when
    // they are apart, by how far.
    float depth = 0.f;
};

// The two parts that are deepest in each other, or nearest to it, one of each
// body. None when a body has no parts.
std::optional<PartOverlap> deepestOverlap(BodyParts body, BodyParts other);

// Two parts of one body, in either order.
struct PartPair
{
    int part = 0;
    int otherPart = 0;
};

// The same between the parts of one body, leaving out those that always touch,
// such as a thigh and its shin.
std::optional<PartOverlap>
    deepestOverlapWithin(BodyParts body, Span<const PartPair> alwaysTouching = {});

struct TimedOverlap
{
    PartOverlap overlap {};
    double time = 0.0;
};

// Keeps the deepest of the overlaps it is shown, and the first of equal ones.
class WorstOverlap
{
public:
    void watch(const std::optional<PartOverlap>& overlap, double time);

    // None before there was anything to see.
    const std::optional<TimedOverlap>& get() const { return worst; }

private:
    std::optional<TimedOverlap> worst {};
};

// How far over the ground the nearer of the part's two ends is: below zero when
// it is under it.
float clearanceOf(const Physics::RoundedSegment& part,
                  const GroundHeight& ground = levelGround);

struct GroundClearance
{
    int part = 0;
    float height = 0.f;
};

// None when the body has no parts.
std::optional<GroundClearance>
    lowestClearance(BodyParts body, const GroundHeight& ground = levelGround);

struct LargestMove
{
    // -1 when nothing moved.
    int index = -1;
    float distance = 0.f;
};

// Of places that are in the same order in both.
LargestMove largestMove(Span<const Vec3> from, Span<const Vec3> to);

// How far apart two poses are where one follows the other: at a loop's end, or
// between two clips.
struct PoseSeam
{
    // In the model's space. -1 when no joint moved.
    int movedNode = -1;
    float distance = 0.f;
    // In radians, about the node's parent. -1 when no joint turned.
    int turnedNode = -1;
    float angle = 0.f;
};

// Of the given nodes, or of all the model's without any.
PoseSeam seamBetween(const Model& model,
                     const Pose& before,
                     const Pose& after,
                     Span<const int> nodes = {});
} // namespace EACPModels
