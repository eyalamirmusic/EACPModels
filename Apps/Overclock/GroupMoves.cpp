#include "GroupMoves.h"

#include <numbers>

namespace OverclockDemo
{
namespace
{
using GroupStances = MotionTrack<Stance>;

constexpr auto halfTurn = std::numbers::pi_v<float>;

// --- Vesper's stances ------------------------------------------------------

Stance watching(float look)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.02f * look, -0.13f, 0.f};
            s.chestTurn = -0.4f + 0.35f * look;
            s.headTurn = 0.9f * look;
            s.leftHand = {0.2f, 1.2f, 0.42f};
            s.rightHand = {-0.18f, 1.14f, 0.32f};
            s.fists = 0.7f;
        });
}

Stance aboutToSpring()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.36f, 0.12f};
            s.hipTurn = -0.3f;
            s.chestTurn = -0.15f;
            s.chestLean = 0.6f;
            s.leftHand = {0.26f, 0.95f, 0.3f};
            s.rightHand = {-0.3f, 0.92f, 0.05f};
            s.fists = 0.4f;
            s.leftFoot.lift = 0.2f;
            s.rightFoot.lift = 0.6f;
        });
}

Stance diving()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestTurn = 0.1f;
            s.chestLean = 0.3f;
            s.headNod = 0.3f;
            s.leftHand = {0.17f, 1.72f, 0.36f};
            s.rightHand = {-0.15f, 1.66f, 0.42f};
            s.leftElbow = {1.f, 0.f, 0.2f};
            s.rightElbow = {-1.f, 0.f, 0.2f};
            s.fists = 0.15f;
            s.leftFoot = {.place = {0.f, 0.06f, -0.42f}, .lift = 0.7f};
            s.rightFoot = {.place = {0.f, 0.2f, 0.2f}, .turn = -0.6f, .lift = 0.8f};
        });
}

Stance rolling()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.hipLean = 0.15f;
            s.chestTurn = 0.2f;
            s.chestLean = 1.05f;
            s.headNod = 0.55f;
            s.leftHand = {0.26f, 0.78f, 0.46f};
            s.rightHand = {-0.24f, 0.8f, 0.44f};
            s.fists = 0.4f;
            s.leftFoot = {.place = {0.02f, 0.5f, -0.26f}, .lift = 0.7f};
            s.rightFoot = {
                .place = {0.06f, 0.42f, 0.52f}, .turn = -0.6f, .lift = 0.7f};
        });
}

Stance upFromTheGround(float turn)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.42f, 0.06f};
            s.hipTurn = turn;
            s.chestTurn = 1.3f * turn;
            s.chestLean = 0.55f;
            s.leftHand = {0.3f, 0.82f, 0.44f};
            s.rightHand = {-0.34f, 0.86f, 0.2f};
            s.fists = 0.5f;
            s.leftFoot.lift = 0.3f;
            s.rightFoot.lift = 0.6f;
        });
}

// Narrow and tall on the balls of the feet, arms wound in, to turn close by.
Stance turningClose()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.06f, 0.f};
            s.hipTurn = 0.f;
            s.chestTurn = 0.35f;
            s.chestLean = 0.05f;
            s.chestSide = 0.12f;
            s.headTurn = 0.7f;
            s.leftHand = {-0.12f, 1.24f, 0.24f};
            s.rightHand = {0.12f, 1.14f, 0.26f};
            s.fists = 0.6f;
            s.leftFoot.lift = 0.35f;
            s.rightFoot = {.turn = -0.5f, .lift = 0.35f};
        });
}

Stance sprinting(float arms)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.14f, 0.06f};
            s.hipTurn = 0.2f * arms;
            s.chestTurn = -0.3f * arms;
            s.chestLean = 0.42f;
            s.leftHand = {0.22f, 1.04f + 0.12f * arms, 0.16f + 0.26f * arms};
            s.rightHand = {-0.22f, 1.04f - 0.12f * arms, 0.16f - 0.26f * arms};
            s.leftElbow = {0.3f, -0.7f, -1.f};
            s.rightElbow = {-0.3f, -0.7f, -1.f};
            s.fists = 0.6f;
            s.leftFoot = {.turn = 0.05f, .lift = 0.2f};
            s.rightFoot = {.turn = 0.05f, .lift = 0.2f};
        });
}

// Both hands down on a back, the legs swung over together to one side.
Stance vaulting(float past)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {};
            s.hipTurn = -0.35f;
            s.hipLean = 0.3f - 0.25f * past;
            s.chestTurn = -0.1f;
            s.chestLean = 0.7f - 0.35f * past;
            s.headNod = 0.05f;
            s.leftHand = {0.2f, 0.86f - 0.18f * past, 0.4f - 0.6f * past};
            s.rightHand = {-0.18f, 0.86f - 0.18f * past, 0.42f - 0.6f * past};
            s.fists = 0.1f;
            s.leftFoot = {.place = {0.2f, 0.7f, -0.42f + 0.34f * past},
                          .turn = 0.3f,
                          .lift = 0.7f};
            s.rightFoot = {.place = {0.42f, 0.66f, 0.12f + 0.44f * past},
                           .turn = -0.5f,
                           .lift = 0.7f};
        });
}

Stance droppingOntoFeet()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.12f, 0.f};
            s.hipTurn = -0.3f;
            s.chestLean = 0.34f;
            s.leftHand = {0.44f, 1.12f, 0.24f};
            s.rightHand = {-0.44f, 1.16f, 0.12f};
            s.fists = 0.3f;
            s.leftFoot.lift = 0.35f;
            s.rightFoot.lift = 0.5f;
        });
}

// On one folded leg, the other out ahead, the chest kept forward over it.
Stance slidingLow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.6f, 0.02f};
            s.hipTurn = -0.25f;
            s.hipLean = 0.1f;
            s.chestTurn = 0.f;
            s.chestLean = 0.7f;
            s.chestSide = -0.15f;
            s.headNod = 0.1f;
            s.leftHand = {0.26f, 0.68f, 0.5f};
            s.rightHand = {-0.46f, 0.3f, -0.05f};
            s.rightElbow = {-1.f, 0.4f, -0.4f};
            s.fists = 0.25f;
            s.leftFoot = {.place = {0.f, 0.f, 0.42f}, .turn = 0.1f, .lift = -0.35f};
            s.rightFoot = {.place = {0.02f, 0.03f, 0.08f}, .turn = 0.f, .lift = 1.f};
        });
}

Stance swayingAside(float side)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.1f * side, -0.24f, 0.05f};
            s.chestTurn = -0.4f - 0.3f * side;
            s.chestLean = 0.32f;
            s.chestSide = 0.42f * side;
            s.leftHand = {0.24f, 1.2f, 0.42f};
            s.rightHand = {-0.2f, 1.1f, 0.32f};
            s.fists = 0.6f;
        });
}

// --- The Wardens' stances --------------------------------------------------

Stance atEase()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.03f, 0.f};
            s.hipTurn = 0.f;
            s.chestTurn = 0.f;
            s.chestLean = 0.05f;
            s.headNod = 0.06f;
            s.leftHand = {0.27f, 0.86f, 0.16f};
            s.rightHand = {-0.27f, 0.86f, 0.16f};
            s.fists = 0.7f;
            s.leftFoot.turn = 0.2f;
            s.rightFoot = {.turn = 0.35f, .lift = 0.f};
        });
}

Stance pacing(float arms)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.05f, 0.01f};
            s.hipTurn = 0.1f * arms;
            s.chestTurn = -0.12f * arms;
            s.chestLean = 0.12f;
            s.leftHand = {0.27f, 0.92f, 0.14f + 0.16f * arms};
            s.rightHand = {-0.27f, 0.92f, 0.14f - 0.16f * arms};
            s.fists = 0.8f;
            s.leftFoot = {.turn = 0.08f};
            s.rightFoot = {.turn = 0.08f, .lift = 0.f};
        });
}

Stance openHanded(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.2f, 0.02f};
            s.hipTurn = -0.35f;
            s.chestTurn = -0.2f;
            s.chestLean = 0.2f;
            s.leftHand = {0.32f, height, 0.44f};
            s.rightHand = {-0.3f, height - 0.1f, 0.36f};
            s.fists = 0.25f;
        });
}

Stance lunging()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.03f, -0.28f, 0.2f};
            s.hipTurn = -0.1f;
            s.chestTurn = 0.15f;
            s.chestLean = 0.5f;
            s.leftHand = {0.24f, 1.02f, 0.7f};
            s.rightHand = {-0.12f, 0.98f, 0.76f};
            s.fists = 0.2f;
            s.rightFoot = {.turn = -0.3f, .lift = 0.6f};
        });
}

Stance offBalance(float amount)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.05f, -0.2f, 0.12f * amount};
            s.chestTurn = 0.3f;
            s.chestLean = 0.2f + 0.45f * amount;
            s.chestSide = -0.18f * amount;
            s.leftHand = {0.46f, 1.02f, 0.34f};
            s.rightHand = {-0.4f, 1.08f, 0.24f};
            s.fists = 0.35f;
        });
}

Stance batonLow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.17f, 0.f};
            s.hipTurn = 0.1f;
            s.chestTurn = 0.2f;
            s.chestLean = 0.16f;
            s.leftHand = {0.26f, 1.2f, 0.34f};
            s.rightHand = {-0.28f, 0.98f, 0.3f};
            s.fists = 1.05f;
        });
}

Stance batonHigh()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.2f, -0.04f};
            s.hipTurn = -0.5f;
            s.chestTurn = -0.6f;
            s.chestLean = 0.1f;
            s.leftHand = {0.1f, 1.26f, 0.46f};
            s.rightHand = {-0.38f, 1.56f, 0.06f};
            s.rightElbow = {-1.f, -0.3f, -0.5f};
            s.fists = 1.05f;
        });
}

Stance batonThrust()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.04f, -0.22f, 0.18f};
            s.hipTurn = 0.4f;
            s.chestTurn = 0.75f;
            s.chestLean = 0.2f;
            s.rightHand = {-0.04f, 1.28f, 0.76f};
            s.rightElbow = {-0.7f, -0.8f, 0.f};
            s.leftHand = {0.24f, 1.16f, 0.1f};
            s.fists = 1.05f;
            s.rightFoot = {.turn = -0.45f, .lift = 0.55f};
        });
}

Stance batonDrawnBack()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.06f, -0.2f, -0.04f};
            s.hipTurn = -0.7f;
            s.chestTurn = -1.05f;
            s.chestLean = 0.1f;
            s.leftHand = {0.f, 1.2f, 0.44f};
            s.rightHand = {-0.56f, 1.3f, -0.12f};
            s.rightElbow = {-1.f, -0.4f, -0.3f};
            s.fists = 1.05f;
        });
}

Stance batonAcross(float past)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.03f, -0.2f, 0.1f};
            s.hipTurn = 0.1f + 0.4f * past;
            s.chestTurn = 0.25f + 0.75f * past;
            s.chestLean = 0.14f;
            s.rightHand = {-0.08f + 0.44f * past, 1.3f, 0.66f - 0.2f * past};
            s.rightElbow = {-0.8f, -0.5f, 0.2f};
            s.leftHand = {0.34f, 1.12f, 0.06f};
            s.fists = 1.05f;
            s.rightFoot = {.turn = -0.4f, .lift = 0.5f};
        });
}

Stance struckBySomething(float force)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.04f, -0.2f, -0.12f * force};
            s.chestTurn = 0.5f * force;
            s.chestLean = 0.3f * force;
            s.chestSide = 0.2f * force;
            s.headNod = 0.35f * force;
            s.leftHand = {0.06f, 1.24f, 0.24f};
            s.rightHand = {-0.42f, 1.02f, 0.2f};
            s.fists = 1.05f;
        });
}

// Bent low with the head tucked in, as one who charges for the hips.
Stance bracedLow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.44f, -0.06f};
            s.hipTurn = 0.f;
            s.hipLean = 0.55f;
            s.chestTurn = 0.f;
            s.chestLean = 0.95f;
            s.headNod = 0.5f;
            s.leftHand = {0.34f, 0.46f, 0.6f};
            s.rightHand = {-0.34f, 0.44f, 0.54f};
            s.leftElbow = {1.f, 0.f, -0.2f};
            s.rightElbow = {-1.f, 0.f, -0.2f};
            s.fists = 0.3f;
            s.rightFoot.lift = 0.5f;
        });
}

Stance stoopingForAShard()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.02f, -0.42f, 0.02f};
            s.hipTurn = 0.1f;
            s.hipLean = 0.4f;
            s.chestTurn = 0.35f;
            s.chestLean = 0.85f;
            s.headNod = -0.1f;
            s.leftHand = {0.32f, 0.78f, 0.36f};
            s.rightHand = {-0.12f, 0.16f, 0.52f};
            s.fists = 0.5f;
            s.rightFoot.lift = 0.6f;
        });
}

Stance woundUpToThrow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.06f, -0.16f, -0.1f};
            s.hipTurn = -0.8f;
            s.chestTurn = -1.1f;
            s.chestLean = 0.f;
            s.leftHand = {0.16f, 1.42f, 0.5f};
            s.rightHand = {-0.46f, 1.56f, -0.2f};
            s.rightElbow = {-1.f, 0.f, -0.2f};
            s.fists = 0.7f;
            s.leftFoot.lift = 0.3f;
        });
}

Stance throwingTheShard(float past)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.04f, -0.2f, 0.16f};
            s.hipTurn = 0.3f + 0.15f * past;
            s.chestTurn = 0.6f + 0.35f * past;
            s.chestLean = 0.25f + 0.3f * past;
            s.rightHand = {-0.12f + 0.3f * past, 1.6f - 0.55f * past, 0.62f};
            s.rightElbow = {-1.f, 0.f, 0.f};
            s.leftHand = {0.3f, 1.1f, 0.05f};
            s.fists = 0.5f - 0.3f * past;
            s.rightFoot = {.turn = -0.4f, .lift = 0.7f};
        });
}

// --- Parts -----------------------------------------------------------------

constexpr auto headingStep = 1.0 / 60.0;

// A body comes down off the kerb over a stride rather than all at once.
Vec3 onGround(Vec3 place)
{
    constexpr auto offTheKerb = 4.6f;
    constexpr auto onTheKerb = 5.04f;

    auto up = smoothly(offTheKerb, onTheKerb, std::abs(place.x));
    auto road = groundAt({std::min(std::abs(place.x), offTheKerb), 0.f, 0.f});
    place.y += std::lerp(road, pavementHeight, up);
    return place;
}

float headingOf(const GroupPart& part, double time)
{
    if (part.headings.empty())
        return part.heading.at(time);

    auto last = part.headings.size() - 1;
    auto index = std::clamp((time - groupFrom) / headingStep, 0.0, double(last));
    auto before = std::min(static_cast<int>(index), last - 1);
    return std::lerp(part.headings[before],
                     part.headings[before + 1],
                     static_cast<float>(index - before));
}

Footing footingOf(const GroupPart& part, double time)
{
    return {.position = onGround(part.place.at(time)),
            .heading = headingOf(part, time)};
}

void lookWhereNeeded(GroupPart& part, float startHeading, const GroupPart& her)
{
    constexpr auto fastest = 6.5f;
    constexpr auto lookAhead = 0.25;
    constexpr auto walking = 0.05f;

    auto heading = startHeading;

    for (auto time = groupFrom; time < loopSeconds + 1.0; time += headingStep)
    {
        auto quickness = 6.f;
        part.headings.add(heading);
        auto here = part.place.at(time);
        auto toward = her.place.at(time) - here;

        if (time < part.facesHerFrom)
        {
            auto next = part.place.at(time + lookAhead) - here;
            next.y = 0.f;
            toward = length(next) > walking
                         ? next
                         : Vec3 {std::sin(heading), 0.f, std::cos(heading)};
        }

        for (const auto& glance: part.glances)
        {
            if (time > glance.from && time < glance.to)
            {
                toward = glance.toward;
                quickness = 12.f;
            }
        }

        auto isCommitted = std::any_of(
            part.commits.begin(),
            part.commits.end(),
            [=](const Hold& hold) { return time > hold.from && time < hold.to; });

        if (isCommitted)
            continue;

        auto wanted = std::atan2(toward.x, toward.z);
        auto off = std::remainder(wanted - heading, 2.f * halfTurn);
        heading += std::clamp(off * quickness, -fastest, fastest)
                   * actionCurve().rateAt(time) * static_cast<float>(headingStep);
    }
}

Vec3 footPlaceOf(const GroupPart& part, Side side, double time)
{
    auto home = footHome(side) + fromHomeToStride(side) * part.stride.at(time);
    return footingOf(part, time).toWorld(home);
}

// A foot steps once the body has left it behind, the other one standing.
void findSteps(GroupPart& part)
{
    constexpr auto step = 1.0 / 120.0;
    // At the end each foot goes to exactly where the loop starts it.
    constexpr auto homeFrom = 87.7;
    constexpr auto swing = 0.25;
    constexpr auto lands = 0.09;
    constexpr auto overlap = 0.8;
    constexpr auto settles = 0.6;

    auto stood = std::array {footPlaceOf(part, Left, groupFrom),
                             footPlaceOf(part, Right, groupFrom)};
    auto turned =
        std::array {headingOf(part, groupFrom), headingOf(part, groupFrom)};
    auto free = std::array {groupFrom, groupFrom};

    for (auto time = groupFrom; time < loopSeconds + settles; time += step)
    {
        auto farEnough = time < homeFrom ? 0.17f : 0.004f;
        auto turnedEnough = time < homeFrom ? 0.45f : 0.01f;
        auto flight =
            std::find_if(part.flights.begin(),
                         part.flights.end(),
                         [=](const Flight& each)
                         { return time >= each.from && time < each.from + step; });

        if (flight != part.flights.end())
        {
            for (auto side: {Left, Right})
            {
                auto& steps = part.steps[side];
                auto starts = flight->from + 0.1;

                if (!steps.empty())
                    steps.back().end = std::min(steps.back().end, starts);

                steps.add({.start = starts,
                           .end = flight->to,
                           .height = 0.f,
                           .ahead = 0.0});
                stood[side] = footPlaceOf(part, side, flight->to);
                turned[side] = headingOf(part, flight->to);
                free[side] = flight->to;
            }

            time = flight->to;
            continue;
        }

        auto rate = static_cast<double>(actionCurve().rateAt(time));
        auto takes = swing / rate;
        auto worst = 1.f;
        auto stepping = -1;

        for (auto side: {Left, Right})
        {
            if (time < free[side])
                continue;

            auto off = footPlaceOf(part, side, time) - stood[side];
            off.y = 0.f;
            auto turn = std::abs(headingOf(part, time) - turned[side]);
            auto need = std::max(length(off) / farEnough, turn / turnedEnough);

            if (need > worst)
            {
                worst = need;
                stepping = side;
            }
        }

        if (stepping < 0 || time < free[1 - stepping] - takes * (1.0 - overlap))
            continue;

        auto ends = time + takes;
        auto late = lands / rate;
        part.steps[stepping].add(
            {.start = time, .end = ends, .height = 0.07f, .ahead = late});
        auto side = stepping == 0 ? Left : Right;
        stood[stepping] = footPlaceOf(part, side, ends + late);
        turned[stepping] = headingOf(part, ends + late);
        free[stepping] = ends + 0.02;
    }
}

GroupPart vespersPart()
{
    auto part = GroupPart {};
    part.place.add(46.4, {0.f, 0.f, 1.f})
        .add(49.0, {0.14f, 0.f, 0.72f}, 0.4f)
        .add(51.2, {-0.1f, 0.f, 0.55f}, 0.3f)
        .add(53.4, {0.f, 0.f, 0.5f}, 0.2f)
        .add(54.95, {0.2f, 0.f, 0.1f}, 0.9f)
        .add(55.5, {0.42f, -0.06f, -0.6f}, 1.f)
        .add(56.0, {0.68f, -0.28f, -1.35f}, 1.f)
        .add(56.4, {0.9f, -0.44f, -1.9f}, 1.f)
        .add(56.8, {1.1f, -0.56f, -2.35f}, 1.f)
        .add(57.2, {1.3f, -0.17f, -2.72f}, 1.f)
        .add(57.55, {1.45f, 0.f, -2.92f}, 0.4f)
        .add(58.1, {1.66f, 0.f, -2.72f}, 0.8f)
        .add(58.7, {1.98f, 0.f, -2.1f}, 1.f)
        .add(59.3, {2.2f, 0.f, -1.3f}, 1.f)
        .add(59.9, {2.27f, 0.f, -0.42f}, 1.f)
        .add(60.45, {1.68f, 0.f, 0.08f}, 1.f)
        .add(60.95, {1.13f, 0.22f, 0.5f}, 1.f)
        .add(61.4, {0.66f, 0.3f, 0.95f}, 1.f)
        .add(61.9, {0.16f, 0.2f, 1.42f}, 1.f)
        .add(62.35, {-0.22f, 0.f, 1.8f}, 0.8f)
        .add(62.95, {-0.58f, 0.f, 1.85f}, 0.8f)
        .add(63.45, {-0.76f, 0.f, 1.3f}, 1.f)
        .add(64.2, {-0.84f, 0.f, 0.3f}, 1.f)
        .add(65.0, {-0.86f, 0.f, -0.7f}, 1.f)
        .add(65.6, {-0.84f, 0.f, -1.22f}, 0.7f)
        .add(66.7, {-0.72f, 0.f, -1.5f}, 0.3f)
        .add(67.6, {-0.7f, 0.f, -1.5f});
    part.heading.add(46.6, halfTurn)
        .add(49.4, halfTurn + 0.45f, 0.2f)
        .add(51.4, halfTurn - 0.55f, 0.2f)
        .add(53.3, halfTurn + 0.05f, 0.3f)
        .add(54.95, halfTurn - 0.36f)
        .add(56.9, halfTurn - 0.36f)
        .add(58.2, 6.05f, 0.9f)
        .add(59.9, 11.5f, 0.6f)
        .add(60.45, 11.78f)
        .add(62.2, 11.78f)
        .add(63.3, 9.64f, 0.2f)
        .add(65.5, 9.6f, 0.2f)
        .add(66.9, 12.4f, 0.2f)
        .add(67.6, 12.5f);
    part.pitch.add(54.95, 0.f)
        .add(55.5, 1.1f, 1.f)
        .add(56.0, 2.2f, 1.f)
        .add(56.4, 3.5f, 1.f)
        .add(56.8, 4.95f, 1.f)
        .add(57.2, 5.95f, 1.f)
        .add(57.5, 2.f * halfTurn)
        .add(60.5, 2.f * halfTurn)
        .add(61.05, 2.f * halfTurn + 0.42f, 0.2f)
        .add(61.9, 2.f * halfTurn);
    part.stride.add(57.55, 0.f)
        .add(58.3, 0.8f)
        .add(60.4, 1.f)
        .add(62.35, 0.2f)
        .add(63.0, 0.5f)
        .add(63.4, 0.2f)
        .add(65.6, 0.f);
    part.flights = {{vesper, 54.95, 57.55, 0.4},
                    {vesper, 60.45, 62.35, 0.4},
                    {vesper, 63.35, 65.6, 0.5}};
    part.stances.add(46.0, onGuard())
        .add(47.3, watching(-0.6f), 0.4f)
        .add(48.6, watching(0.8f), 0.4f)
        .add(50.2, onGuard(), 0.4f)
        .add(51.2, watching(-0.9f), 0.4f)
        .add(52.6, watching(0.5f), 0.4f)
        .add(53.5, onGuard(), 0.4f)
        .add(54.7, aboutToSpring(), 0.4f)
        .add(55.45, diving(), 0.4f)
        .add(55.75, diving(), 0.3f)
        .add(56.2, rolling(), 0.4f)
        .add(56.85, rolling(), 0.3f)
        .add(57.45, upFromTheGround(-0.2f), 0.4f)
        .add(58.0, upFromTheGround(0.3f), 0.5f)
        .add(58.7, turningClose(), 0.4f)
        .add(59.4, turningClose(), 0.4f)
        .add(59.95, sprinting(1.f), 0.5f)
        .add(60.4, sprinting(-0.6f), 0.4f)
        .add(60.85, vaulting(0.f), 0.5f)
        .add(61.6, vaulting(1.f), 0.6f)
        .add(62.1, droppingOntoFeet(), 0.5f)
        .add(62.6, upFromTheGround(-0.4f), 0.4f)
        .add(63.1, sprinting(0.5f), 0.5f)
        .add(63.65, slidingLow(), 0.2f)
        .add(65.1, slidingLow(), 0.2f)
        .add(65.75, upFromTheGround(-0.3f), 0.5f)
        .add(66.55, swayingAside(1.f), 0.3f)
        .add(67.4, onGuard(), 0.2f)
        .add(groupUntil, onGuard());
    return part;
}

void addThrow(GroupStances& stances, double released)
{
    stances.add(released - 1.15, stoopingForAShard(), 0.2f)
        .add(released - 0.4, woundUpToThrow(), 0.4f)
        .strike(released, throwingTheShard(0.f), 1.5f)
        .add(released + 0.3, throwingTheShard(1.f), 0.4f);
}

void walkIn(GroupPart& part, double from, double to, double period)
{
    part.stances.add(46.0, atEase()).add(from, atEase(), 0.2f);
    auto arms = 1.f;

    for (auto time = from + period; time < to; time += period)
    {
        part.stances.add(time, pacing(arms), 0.2f);
        arms = -arms;
    }

    part.stride.add(46.0, 1.f).add(to, 1.f).add(to + 1.2, 0.f);
}

GroupPart firstWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 46.0, .commits = {{55.2, 56.8}}};
    part.place.add(46.3, {0.f, 0.f, -1.f})
        .add(48.6, {-0.25f, 0.f, -1.8f}, 0.4f)
        .add(51.0, {-0.75f, 0.f, -1.9f}, 0.3f)
        .add(53.6, {-0.55f, 0.f, -1.75f}, 0.3f)
        .add(55.6, {-0.42f, 0.f, -1.4f}, 0.4f)
        .add(57.2, {-0.4f, 0.f, -1.2f})
        .add(60.2, {0.1f, 0.f, -1.7f}, 0.5f)
        .add(63.0, {0.95f, 0.f, -2.1f}, 0.5f)
        .add(66.5, {1.25f, 0.f, -1.95f});
    part.stances.add(46.0, onGuard())
        .add(47.6, openHanded(1.2f), 0.4f)
        .add(50.1, onGuard(), 0.3f)
        .add(52.4, openHanded(1.3f), 0.3f)
        .add(54.5, aboutToSpring(), 0.3f)
        .strike(55.45, lunging(), 1.5f)
        .add(56.0, offBalance(1.f), 0.4f)
        .add(57.4, offBalance(0.3f), 0.4f)
        .add(58.9, openHanded(1.15f), 0.3f)
        .add(61.8, onGuard(), 0.3f)
        .add(64.6, openHanded(1.3f), 0.3f)
        .add(67.4, onGuard())
        .add(groupUntil, onGuard());
    return part;
}

// Swings a baton level at Vesper as she slides by under it.
GroupPart secondWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 49.8, .commits = {{63.75, 65.2}}};
    walkIn(part, 46.5, 51.4, 0.52);
    part.place.add(46.4, {-5.05f, 0.f, -5.f})
        .add(48.9, {-3.9f, 0.f, -3.5f}, 0.9f)
        .add(51.6, {-2.75f, 0.f, -1.95f}, 0.5f)
        .add(53.8, {-2.35f, 0.f, -1.2f}, 0.4f)
        .add(57.0, {-2.35f, 0.f, -0.75f}, 0.3f)
        .add(60.4, {-2.1f, 0.f, -0.1f}, 0.5f)
        .add(63.4, {-1.95f, 0.f, 0.36f}, 0.2f)
        .add(64.6, {-1.86f, 0.f, 0.44f})
        .add(66.8, {-1.95f, 0.f, 0.7f});
    part.stances.add(52.0, batonLow(), 0.3f)
        .add(54.4, batonHigh(), 0.3f)
        .add(57.6, batonLow(), 0.3f)
        .add(60.6, batonHigh(), 0.3f)
        .add(62.6, batonLow(), 0.4f)
        .add(63.55, batonDrawnBack(), 0.2f)
        .add(63.7, batonDrawnBack(), 0.4f)
        .add(64.15, batonAcross(0.f), 1.f)
        .add(64.6, batonAcross(1.f), 0.4f)
        .add(65.3, batonAcross(0.9f), 0.2f)
        .add(66.6, batonLow(), 0.3f)
        .add(67.6, batonHigh())
        .add(groupUntil, batonHigh());
    part.batonAlong.add(46.0, {0.f, -0.2f, 1.f})
        .add(52.0, {0.3f, 0.45f, 1.f})
        .add(54.4, {0.35f, 1.f, 0.35f})
        .add(57.6, {0.3f, 0.35f, 1.f})
        .add(60.6, {0.35f, 1.f, 0.35f})
        .add(62.6, {0.f, 0.4f, 1.f})
        .add(63.6, {-1.f, 0.15f, -0.4f}, 0.2f)
        .add(63.85, {-1.f, 0.05f, 0.35f}, 1.f)
        .add(64.15, {-0.1f, 0.f, 1.f}, 1.f)
        .add(64.6, {1.f, 0.f, 0.45f}, 0.4f)
        .add(65.3, {1.f, 0.05f, 0.3f})
        .add(66.6, {0.3f, 0.4f, 1.f})
        .add(67.6, {0.35f, 1.f, 0.35f});
    part.batonHeld.add(50.8, 0.f).add(52.2, 1.f);
    return part;
}

// Thrusts a baton that Vesper turns along, and takes a shard meant for her.
GroupPart thirdWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 50.2, .commits = {{58.2, 61.0}}};
    walkIn(part, 46.9, 51.9, 0.55);
    part.place.add(46.8, {5.05f, 0.f, -5.f})
        .add(49.4, {3.8f, 0.f, -3.6f}, 0.9f)
        .add(52.0, {2.6f, 0.f, -2.1f}, 0.6f)
        .add(54.0, {2.15f, 0.f, -1.45f}, 0.4f)
        .add(56.2, {1.95f, 0.f, -1.15f}, 0.4f)
        .add(57.9, {1.34f, 0.f, -0.98f}, 0.2f)
        .add(58.75, {1.28f, 0.f, -1.12f}, 0.2f)
        .add(59.4, {1.27f, 0.f, -1.08f})
        .add(60.4, {1.12f, 0.f, -0.82f}, 0.4f)
        .add(62.6, {1.5f, 0.f, -0.62f}, 0.5f)
        .add(66.6, {1.75f, 0.f, 0.2f});
    part.stances.add(52.6, batonHigh(), 0.3f)
        .add(54.6, batonLow(), 0.3f)
        .add(55.3, batonHigh(), 0.4f)
        .add(56.0, offBalance(0.4f), 0.4f)
        .add(57.4, batonLow(), 0.4f)
        .add(58.2, batonDrawnBack(), 0.3f)
        .strike(58.8, batonThrust(), 1.5f)
        .add(59.4, batonThrust(), 0.1f)
        .strike(59.75, struckBySomething(1.f), 1.4f)
        .add(60.6, struckBySomething(0.8f), 0.2f)
        .add(62.4, struckBySomething(0.4f), 0.3f)
        .add(64.6, batonLow(), 0.3f)
        .add(66.9, batonLow())
        .add(groupUntil, batonLow());
    part.batonAlong.add(46.0, {0.f, -0.2f, 1.f})
        .add(52.6, {0.35f, 1.f, 0.35f})
        .add(54.6, {0.2f, 0.4f, 1.f})
        .add(55.3, {0.3f, 1.f, 0.4f})
        .add(57.4, {0.f, 0.3f, 1.f})
        .add(58.2, {0.05f, 0.05f, 1.f})
        .add(59.4, {0.03f, 0.f, 1.f})
        .add(59.9, {-0.3f, -0.5f, 1.f})
        .add(62.4, {-0.1f, -0.5f, 1.f})
        .add(64.6, {0.25f, 0.4f, 1.f});
    part.batonHeld.add(51.4, 0.f).add(52.8, 1.f);
    return part;
}

GroupPart fourthWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 52.4};
    walkIn(part, 46.2, 53.2, 0.5);
    part.place.add(46.1, {-6.35f, 0.f, 12.9f})
        .add(47.2, {-5.2f, 0.f, 11.9f}, 0.8f)
        .add(50.0, {-3.1f, 0.f, 7.8f}, 1.f)
        .add(52.6, {-2.3f, 0.f, 4.1f}, 0.7f)
        .add(54.4, {-2.2f, 0.f, 3.1f}, 0.3f)
        .add(58.6, {-2.15f, 0.f, 2.85f}, 0.3f)
        .add(62.4, {-2.3f, 0.f, 2.95f}, 0.2f)
        .add(64.6, {-1.7f, 0.f, 2.7f}, 0.4f)
        .add(67.0, {-0.65f, 0.f, 2.55f});
    part.stances.add(54.0, openHanded(1.25f), 0.2f);
    addThrow(part.stances, 56.8);
    addThrow(part.stances, 59.3);
    part.stances.add(60.8, onGuard(), 0.2f);
    addThrow(part.stances, 63.0);
    part.stances.add(64.6, openHanded(1.2f), 0.3f)
        .add(66.4, openHanded(1.35f), 0.3f)
        .add(groupUntil, openHanded(1.28f));
    return part;
}

// Charges low, and is what Vesper vaults over.
GroupPart fifthWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 51.8, .commits = {{60.1, 63.2}}};
    walkIn(part, 46.4, 52.6, 0.47);
    part.place.add(46.3, {6.35f, 0.f, 12.4f})
        .add(47.3, {5.2f, 0.f, 11.5f}, 0.8f)
        .add(50.0, {3.3f, 0.f, 7.2f}, 1.f)
        .add(52.4, {2.2f, 0.f, 3.8f}, 0.7f)
        .add(54.2, {1.85f, 0.f, 2.95f}, 0.4f)
        .add(57.4, {1.45f, 0.f, 2.3f}, 0.5f)
        .add(59.6, {0.72f, 0.f, 1.3f}, 0.7f)
        .add(60.5, {0.56f, 0.f, 1.06f}, 0.2f)
        .add(62.8, {0.6f, 0.f, 1.02f}, 0.2f)
        .add(66.4, {0.72f, 0.f, 1.4f});
    part.stances.add(53.4, onGuard(), 0.3f)
        .add(55.8, openHanded(1.1f), 0.3f)
        .add(58.2, onGuard(), 0.4f)
        .add(59.5, aboutToSpring(), 0.5f)
        .add(60.5, bracedLow(), 0.2f)
        .add(62.2, bracedLow(), 0.1f)
        .add(63.5, offBalance(0.9f), 0.4f)
        .add(65.2, offBalance(0.2f), 0.3f)
        .add(67.0, onGuard())
        .add(groupUntil, onGuard());
    return part;
}

GroupPart sixthWardensPart()
{
    auto part = GroupPart {.facesHerFrom = 52.8};
    walkIn(part, 46.7, 53.0, 0.58);
    part.place.add(46.6, {6.35f, 0.f, -12.4f})
        .add(47.8, {5.2f, 0.f, -11.5f}, 0.8f)
        .add(50.6, {2.9f, 0.f, -8.2f}, 1.f)
        .add(53.0, {1.35f, 0.f, -5.5f}, 0.6f)
        .add(54.4, {1.15f, 0.f, -5.1f}, 0.3f)
        .add(58.2, {1.15f, 0.f, -5.0f}, 0.2f)
        .add(61.6, {0.7f, 0.f, -4.5f}, 0.5f)
        .add(65.4, {0.35f, 0.f, -4.2f}, 0.3f)
        .add(67.2, {0.3f, 0.f, -4.f});
    part.stances.add(53.6, onGuard(), 0.2f);
    addThrow(part.stances, 55.4);
    addThrow(part.stances, 58.4);
    part.stances.add(60.4, openHanded(1.1f), 0.2f);
    addThrow(part.stances, 63.6);
    addThrow(part.stances, 65.8);
    part.stances.add(67.3, onGuard()).add(groupUntil, onGuard());
    return part;
}

Vector<GroupPart> makeParts()
{
    auto parts = Vector<GroupPart> {};
    parts.add(vespersPart());
    parts.add(firstWardensPart());
    parts.add(secondWardensPart());
    parts.add(thirdWardensPart());
    parts.add(fourthWardensPart());
    parts.add(fifthWardensPart());
    parts.add(sixthWardensPart());

    for (int i = 0; i < parts.size(); ++i)
        addFinale(parts[i], i);

    for (int i = 0; i < parts.size(); ++i)
    {
        if (i != vesper)
            lookWhereNeeded(
                parts[i], i == warden ? 0.f : doorwayOf(i).heading, parts[vesper]);

        findSteps(parts[i]);
    }

    return parts;
}

const GroupPart& partOf(int fighter)
{
    static const auto parts = makeParts();
    return parts[fighter];
}
} // namespace

bool isGroupFighting(double time)
{
    return time >= groupFrom && time < loopSeconds;
}

Footing doorwayOf(int fighter)
{
    static constexpr auto doorways =
        std::array {Footing {{-5.05f, pavementHeight, -5.f}, 0.75f},
                    Footing {{5.05f, pavementHeight, -5.f}, -0.75f},
                    Footing {{-6.35f, pavementHeight, 12.9f}, 0.5f * halfTurn},
                    Footing {{6.35f, pavementHeight, 12.4f}, -0.5f * halfTurn},
                    Footing {{6.35f, pavementHeight, -12.4f}, -0.5f * halfTurn}};
    return doorways[fighter - warden - 1];
}

Placement groupPlacementAt(int fighter, double time)
{
    constexpr auto outOfSight = 8.f;

    const auto& part = partOf(fighter);
    auto footing = footingOf(part, time);

    if (isGoneAt(fighter, time))
        footing.position.y -= outOfSight;

    return {.position = footing.position,
            .heading = footing.heading,
            .pitch = part.pitch.at(time)};
}

const MotionTrack<Stance>& groupStances(int fighter)
{
    return partOf(fighter).stances;
}

const Vector<FootStep>& groupSteps(int fighter, Side side)
{
    return partOf(fighter).steps[side];
}

float groupStrideAt(int fighter, double time)
{
    return partOf(fighter).stride.at(time);
}

Span<const Flight> groupFlights(int fighter)
{
    const auto& fighterFlights = partOf(fighter).flights;
    return {fighterFlights.data(), fighterFlights.size()};
}

BatonAim batonAimAt(int fighter, double time)
{
    if (!isGroupFighting(time) || isBackInDoorway(fighter, time))
        return {};

    const auto& part = partOf(fighter);
    return {.along = normalize(part.batonAlong.at(time)),
            .amount = part.batonHeld.at(time)};
}

Vector<Contact> groupContacts()
{
    auto handOnTheBack = Contact {.name = "Vesper's left hand on the bent back",
                                  .kind = Contact::Kind::Hold,
                                  .striker = vesper,
                                  .part = Contact::Part::LeftHand,
                                  .struck = 5,
                                  .spot = Spot::Back,
                                  .beside = {0.09f, 0.f, 0.09f},
                                  .time = 61.1,
                                  .hold = 0.25,
                                  .comes = 0.24,
                                  .leaves = 0.4};
    auto otherHand = handOnTheBack;
    otherHand.name = "Vesper's right hand on the bent back";
    otherHand.part = Contact::Part::RightHand;
    otherHand.beside = handOnTheBack.beside * -1.f;
    auto contacts = finaleContacts();
    contacts.add(handOnTheBack);
    contacts.add(otherHand);
    return contacts;
}

CircuitPatch circuitPatchAt(double seconds)
{
    struct Flicker
    {
        int fighter = warden;
        double from = 0.0;
        double lasts = 0.0;
        float radius = 0.8f;
    };

    static constexpr auto flickers = std::array {Flicker {2, 47.5, 0.16, 0.7f},
                                                 Flicker {2, 47.74, 0.3, 0.95f},
                                                 Flicker {3, 48.6, 0.22, 0.8f},
                                                 Flicker {6, 49.2, 0.3, 1.f},
                                                 Flicker {4, 49.95, 0.18, 0.9f},
                                                 Flicker {4, 50.2, 0.34, 1.1f},
                                                 Flicker {5, 50.7, 0.3, 1.1f},
                                                 Flicker {2, 51.15, 0.2, 1.f},
                                                 Flicker {4, 51.45, 0.3, 1.2f},
                                                 Flicker {5, 51.8, 0.26, 1.2f},
                                                 Flicker {3, 52.12, 0.22, 1.1f},
                                                 Flicker {1, 52.4, 0.26, 1.2f},
                                                 Flicker {6, 52.7, 0.2, 1.2f},
                                                 Flicker {2, 52.94, 0.2, 1.3f}};
    constexpr auto opens = 0.05;

    constexpr auto beforeTheBreak = 0.18;
    constexpr auto afterTheBreak = 0.5;
    constexpr auto roundABody = 1.45f;

    auto time = loopTime(seconds);

    for (const auto& fall: falls)
    {
        auto from = fall.breaks - beforeTheBreak;
        auto to = fall.breaks + afterTheBreak;

        if (circuitWipeAt(time).reach > 0.f || time < from || time >= to)
            continue;

        auto open = smoothly(from, fall.breaks, time)
                    * (1.f - smoothly(fall.breaks + 0.2, to, time));
        return {.centre = fall.lies, .radius = roundABody * open};
    }

    for (const auto& flicker: flickers)
    {
        auto ends = flicker.from + flicker.lasts;

        if (time < flicker.from || time >= ends)
            continue;

        auto open = smoothly(flicker.from, flicker.from + opens, time)
                    * (1.f - smoothly(ends - opens, ends, time));
        return {.centre = groupPlacementAt(flicker.fighter, time).position,
                .radius = flicker.radius * open};
    }

    return {};
}
} // namespace OverclockDemo
