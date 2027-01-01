#include "FootPlacing.h"

#include "LimbSolve.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
struct HipTether
{
    // From the hip to where the ankle is to be.
    Vec3 toAnkle {};
    float longest = 0.f;
};

// Gives way little by little as the leg gets near its full length, so that the
// knee does not snap straight.
float softenedStretch(float distance, float yieldsFrom, float longest)
{
    auto left = longest - yieldsFrom;

    if (distance <= yieldsFrom)
        return distance;

    return yieldsFrom + left * (1.f - std::exp((yieldsFrom - distance) / left));
}

HipTether tetherTo(const BodyFit& fit, const BodyPose& body, const FootGoal& goal)
{
    constexpr auto firmlyYieldsFrom = 0.97f;
    constexpr auto leastGive = 0.004f;

    auto joints = limbJointsOf(goal.foot);
    auto places = fit.placesOf(body);
    auto hip = places.of(joints.upper);
    auto knee = places.of(joints.lower);
    auto ankle = places.of(joints.end);
    auto legLength = length(knee - hip) + length(ankle - knee);

    auto toAnkle = goal.place - (fit.placeOf(body, goal.point) - ankle) - hip;
    auto stretched = length(ankle - hip) / legLength;
    auto yieldsFrom = std::lerp(
        std::max(stretched, firmlyYieldsFrom), firmlyYieldsFrom, goal.firmness);
    auto straightest = std::lerp(std::max(stretched + leastGive, straightestReach),
                                 straightestReach,
                                 goal.firmness);
    return {.toAnkle = toAnkle,
            .longest = softenedStretch(
                length(toAnkle), legLength * yieldsFrom, legLength * straightest)};
}

// The least that brings both hips within reach of their ankles.
Vec3 shiftWithin(const Array<HipTether, 2>& tethers)
{
    constexpr auto rounds = 24;
    auto shift = Vec3 {};

    for (int i = 0; i < rounds; ++i)
    {
        for (const auto& tether: tethers)
        {
            auto left = tether.toAnkle - shift;
            auto distance = length(left);

            if (distance > tether.longest && distance > 0.f)
                shift += left * ((distance - tether.longest) / distance);
        }
    }

    return shift;
}
} // namespace

PlacedFeet placeFeet(const BodyFit& fit,
                     const BodyPose& body,
                     const Array<FootGoal, 2>& goals,
                     float furthestShift)
{
    auto shift =
        shiftWithin({tetherTo(fit, body, goals[0]), tetherTo(fit, body, goals[1])});

    if (auto distance = length(shift); distance > furthestShift)
        shift = shift * (furthestShift / distance);

    auto result =
        PlacedFeet {.body = fit.shifted(body, shift), .pelvisShift = shift};

    for (int i = 0; i < goals.size(); ++i)
    {
        const auto& goal = goals[i];
        auto placed = bentToPlace(
            fit,
            result.body,
            {.limb = goal.foot, .point = goal.point, .place = goal.place},
            goal.firmness);
        result.body = placed.body;
        result.shortBy[i] = placed.shortBy;
    }

    return result;
}
} // namespace EACPModels
