#include "ChainContacts.h"

#include "Rotations.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
constexpr auto closestCentre = 1e-5f;
// A capsule further in front of a panel than this is something else's to push.
constexpr auto deepestInFront = 0.1f;

float squareOf(float value)
{
    return value * value;
}

float sineFor(float cosine)
{
    return std::sqrt(std::max(1.f - squareOf(cosine), 0.f));
}

// How far a capsule reaches past its middle line after some of that is used up
// going another way.
float reachLeft(float reach, float across, float along)
{
    return std::sqrt(
        std::max(squareOf(reach) - squareOf(across) - squareOf(along), 0.f));
}

struct Obstacle
{
    Vec3 centre;
    Vec3 axis;
    float radius = 0.f;
    // Whether it is the tip that has to be clear of it, or all of the link.
    bool isAtTip = true;
};

bool isInReach(const ChainLink& link, const RoundedSegment& segment)
{
    auto middle = link.start + link.direction * (link.length * 0.5f);
    auto along = std::clamp(projectOnto(segment, middle), 0.f, 1.f);
    auto apart = segment.at(along) - middle;
    auto width = link.isPanel ? link.halfWidth + deepestInFront : 0.f;
    auto reach =
        link.length * 0.5f + segment.radius + std::max(link.clearance, 0.f) + width;
    return dot(apart, apart) < squareOf(reach);
}

Vec3 directionAroundCord(const ChainLink& link, const Obstacle& obstacle)
{
    auto toCentre = obstacle.centre - link.start;
    auto distance = length(toCentre);
    auto kept = obstacle.radius + link.clearance;
    if (distance < closestCentre || kept <= 0.f)
        return link.direction;

    auto straight = toCentre / distance;
    auto cosine = dot(link.direction, straight);
    auto tangent = std::sqrt(std::max(squareOf(distance) - squareOf(kept), 0.f));
    auto passesBy = !obstacle.isAtTip && tangent <= link.length;
    auto highest =
        passesBy ? tangent / distance
                 : (squareOf(link.length) + squareOf(distance) - squareOf(kept))
                       / (2.f * link.length * distance);
    if (cosine <= highest)
        return link.direction;

    auto aside = link.direction - straight * cosine;
    constexpr auto headOn = 1e-3f;
    auto side = length(aside) > headOn
                    ? normalize(aside)
                    : facingAlong(straight, obstacle.axis) * Vec3 {0.f, 0.f, 1.f};

    auto clear = std::max(highest, -1.f);
    return normalize(straight * clear + side * sineFor(clear));
}

// Where an obstacle's middle is, as seen by a panel.
struct BehindPanel
{
    BehindPanel(const ChainLink& link, const Obstacle& obstacle)
    {
        auto toCentre = obstacle.centre - link.start;
        auto across = std::abs(dot(toCentre, cross(link.direction, link.outward)));
        along = dot(toCentre, link.direction);
        height = dot(toCentre, link.outward);
        reach = reachLeft(obstacle.radius + std::max(link.clearance, 0.f),
                          std::max(across - link.halfWidth, 0.f),
                          std::max({along - link.length, -along, 0.f}));
        kept = reach + std::min(link.clearance, 0.f);
    }

    bool isTouched() const
    {
        return reach > 0.f && height < reach + deepestInFront && height + kept > 0.f;
    }

    float along = 0.f;
    float height = 0.f;
    float reach = 0.f;
    // How far the panel has to be in front of it.
    float kept = 0.f;
};

Vec3 directionOfPanel(const ChainLink& link, const Obstacle& obstacle)
{
    auto behind = BehindPanel {link, obstacle};
    if (!behind.isTouched() || behind.along <= closestCentre)
        return link.direction;

    // A panel that starts inside comes out of it gradually.
    auto kept = behind.kept * std::min(behind.along / behind.reach, 1.f);
    if (behind.height + kept <= 0.f)
        return link.direction;

    auto distance = std::hypot(behind.along, behind.height);

    constexpr auto furthestTurn = 1.f;
    auto turn = std::atan2(behind.height, behind.along)
                + std::asin(std::clamp(kept / distance, -1.f, 1.f));
    turn = std::clamp(turn, 0.f, furthestTurn);
    return normalize(link.direction * std::cos(turn)
                     + link.outward * std::sin(turn));
}

Vec3 directionAround(const ChainLink& link, const Obstacle& obstacle)
{
    return link.isPanel ? directionOfPanel(link, obstacle)
                        : directionAroundCord(link, obstacle);
}

Vec3 directionOffGround(const ChainLink& link, float groundHeight)
{
    auto lowest = groundHeight + std::max(link.clearance, 0.f);
    auto rise = (lowest - link.start.y) / link.length;
    if (link.direction.y >= rise)
        return link.direction;

    if (rise >= 1.f)
        return {0.f, 1.f, 0.f};

    auto level = Vec3 {link.direction.x, 0.f, link.direction.z};
    constexpr auto upright = 1e-3f;
    auto way = length(level) > upright ? normalize(level) : Vec3 {1.f, 0.f, 0.f};
    return way * sineFor(rise) + Vec3 {0.f, rise, 0.f};
}

void turnTo(ChainLink& link, const Vec3& direction)
{
    if (link.isPanel)
        link.outward = arcBetween(link.direction, direction) * link.outward;

    link.direction = direction;
}

Vec3 pushOutOf(const ChainLink& link, const Obstacle& obstacle, const Vec3& nearest)
{
    if (link.isPanel)
    {
        auto behind = BehindPanel {link, obstacle};
        return behind.isTouched() ? link.outward * (behind.height + behind.kept)
                                  : Vec3 {};
    }

    auto apart = nearest - obstacle.centre;
    auto distance = length(apart);
    auto depth = obstacle.radius + link.clearance - distance;
    return depth > 0.f && distance > closestCentre ? apart * (depth / distance)
                                                   : Vec3 {};
}

struct ClearingLink
{
    // Whether it had to turn.
    bool clear(const Obstacle& obstacle, const Vec3& travel)
    {
        auto direction = directionAround(link, obstacle);
        if (direction == link.direction)
            return false;

        auto push = length(direction - link.direction) * link.length;
        turnTo(link, direction);
        record({.normal = normalOf(obstacle), .travel = travel, .push = push});
        return push > settled;
    }

    bool clearTip(const MovingCapsule& capsule, const RoundedSegment& segment)
    {
        auto tip = link.tip();
        auto along = std::clamp(projectOnto(segment, tip), 0.f, 1.f);
        return clear({.centre = segment.at(along),
                      .axis = segment.end - segment.start,
                      .radius = segment.radius},
                     capsule.travelAt(along));
    }

    bool clearLength(const MovingCapsule& capsule, const RoundedSegment& segment)
    {
        auto pair = closestBetweenSegments({.start = link.start, .end = link.tip()},
                                           segment);
        auto centre = segment.at(pair.onB);
        auto isWithin = pair.onA > 0.f && pair.onA < 1.f;
        auto kept = segment.radius + link.clearance;
        if (!isWithin || length(centre - link.start) <= kept)
            return false;

        return clear({.centre = centre,
                      .axis = segment.end - segment.start,
                      .radius = segment.radius,
                      .isAtTip = false},
                     capsule.travelAt(pair.onB));
    }

    bool clearGround(float height)
    {
        auto direction = directionOffGround(link, height);
        if (direction == link.direction)
            return false;

        auto push = length(direction - link.direction) * link.length;
        turnTo(link, direction);
        record({.normal = {0.f, 1.f, 0.f}, .travel = {}, .push = push});
        return push > settled;
    }

    Vec3 normalOf(const Obstacle& obstacle) const
    {
        if (link.isPanel)
            return link.outward;

        auto along = std::clamp(
            dot(obstacle.centre - link.start, link.direction), 0.f, link.length);
        auto apart = link.start + link.direction * along - obstacle.centre;
        return normalize(apart);
    }

    void record(const ChainContact& touched)
    {
        if (touched.push > contact.push)
            contact = touched;
    }

    static constexpr auto settled = 1e-5f;

    ChainLink& link;
    ChainContact contact;
};
} // namespace

RoundedSegment MovingCapsule::at(float amount) const
{
    return {.start = lerp(from.start, to.start, amount),
            .end = lerp(from.end, to.end, amount),
            .radius = to.radius};
}

Vec3 MovingCapsule::travelAt(float along) const
{
    return to.at(along) - from.at(along);
}

void pushClear(ChainLink& link, Span<const MovingCapsule> capsules, float amount)
{
    for (auto& capsule: capsules)
    {
        auto segment = capsule.at(amount);
        if (!isInReach(link, segment))
            continue;

        auto end = link.tip();
        auto pair =
            closestBetweenSegments({.start = link.start, .end = end}, segment);
        auto push = pushOutOf(link,
                              {.centre = segment.at(pair.onB),
                               .axis = segment.end - segment.start,
                               .radius = segment.radius},
                              lerp(link.start, end, pair.onA));
        if (push == Vec3 {})
            continue;

        auto atEnd = pair.onA;
        auto atStart = 1.f - atEnd;
        auto share = 1.f / (squareOf(atStart) + squareOf(atEnd));
        link.start += push * (atStart * share);
        end += push * (atEnd * share);
        link.length = length(end - link.start);
        link.direction = (end - link.start) / link.length;
    }
}

ChainContact turnClear(ChainLink& link,
                       Span<const MovingCapsule> capsules,
                       float amount,
                       float groundHeight)
{
    constexpr auto mostRounds = 6;
    auto clearing = ClearingLink {.link = link, .contact = {}};

    for (int round = 0; round < mostRounds; ++round)
    {
        auto hasTurned = false;
        for (auto& capsule: capsules)
        {
            auto segment = capsule.at(amount);
            if (!isInReach(link, segment))
                continue;

            hasTurned |= clearing.clearLength(capsule, segment);
            hasTurned |= clearing.clearTip(capsule, segment);
        }

        hasTurned |= clearing.clearGround(groundHeight);
        if (!hasTurned)
            break;
    }

    return clearing.contact;
}
} // namespace EACPModels::Physics
