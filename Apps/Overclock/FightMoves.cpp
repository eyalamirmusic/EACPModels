#include "GroupMoves.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace OverclockDemo
{
namespace
{
constexpr auto pi = std::numbers::pi_v<float>;

// A stretch of the loop with moves in it; outside them all stand on guard.
struct Passage
{
    double from = 0.0;
    double to = 0.0;
};

constexpr auto exchange = Passage {0.0, 12.0};
constexpr auto pressing = Passage {12.0, 24.0};
constexpr auto throwing = Passage {24.0, 36.0};
constexpr auto countering = Passage {36.0, groupFrom};
constexpr auto grouping = Passage {groupFrom, loopSeconds};
constexpr auto westHit = wallImpacts[0].seconds;
constexpr auto eastHit = wallImpacts[1].seconds;

bool isIn(const Passage& passage, double time)
{
    return time >= passage.from && time < passage.to;
}

// --- Stances ---------------------------------------------------------------

Stance gathered()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.03f, -0.19f, -0.05f};
            s.hipTurn = -0.7f;
            s.chestTurn = -0.6f;
            s.chestLean = 0.2f;
        });
}

Stance leadPunch(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.03f, -0.17f, 0.12f};
            s.hipTurn = -0.85f;
            s.chestTurn = -0.95f;
            s.chestLean = 0.16f;
            s.leftHand = {0.02f, height, 0.74f};
            s.leftElbow = {0.8f, -0.7f, 0.f};
            s.leftRoll = 0.9f;
            s.rightHand = {-0.08f, 1.32f, 0.22f};
            s.rightFoot.lift = 0.25f;
        });
}

Stance rearPunch(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.05f, -0.18f, 0.14f};
            s.hipTurn = 0.3f;
            s.chestTurn = 0.62f;
            s.chestLean = 0.2f;
            s.rightHand = {0.f, height, 0.76f};
            s.rightElbow = {-0.8f, -0.7f, 0.f};
            s.rightRoll = 0.9f;
            s.leftHand = {0.14f, 1.36f, 0.24f};
            s.rightFoot = {.turn = -0.45f, .lift = 0.55f};
        });
}

Stance leadHook()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.05f, -0.17f, 0.08f};
            s.hipTurn = -1.05f;
            s.chestTurn = -1.2f;
            s.chestLean = 0.12f;
            s.leftHand = {-0.12f, 1.5f, 0.55f};
            s.leftElbow = {1.f, -0.05f, -0.1f};
            s.leftRoll = 0.5f;
            s.rightHand = {-0.1f, 1.36f, 0.2f};
            s.leftFoot.lift = 0.3f;
        });
}

Stance ducking()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.1f, -0.37f, -0.02f};
            s.hipTurn = -0.3f;
            s.chestTurn = 0.f;
            s.chestLean = 0.55f;
            s.chestSide = 0.3f;
            s.leftHand = {0.18f, 1.12f, 0.42f};
            s.rightHand = {-0.04f, 1.1f, 0.4f};
            s.rightFoot.lift = 0.4f;
        });
}

Stance guardingOutside(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {-0.06f, -0.17f, -0.04f};
            s.hipTurn = -0.2f;
            s.chestTurn = 0.05f;
            s.chestSide = -0.1f;
            s.rightHand = {-0.02f, height, 0.42f};
            s.rightElbow = {-0.7f, -1.f, 0.f};
            s.leftHand = {0.16f, 1.24f, 0.34f};
        });
}

Stance guardingLead(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.05f, -0.17f, -0.04f};
            s.hipTurn = -0.7f;
            s.chestTurn = -0.7f;
            s.chestSide = 0.08f;
            s.leftHand = {0.12f, height, 0.44f};
            s.leftElbow = {0.7f, -0.9f, 0.f};
            s.rightHand = {-0.1f, 1.26f, 0.26f};
        });
}

Stance struckInTheChest(float force)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.17f, -0.1f * force};
            s.hipTurn = -0.45f;
            s.chestTurn = -0.15f;
            s.chestLean = -0.22f * force;
            s.headNod = 0.3f * force;
            s.leftHand = {0.24f, 1.18f, 0.44f};
            s.rightHand = {-0.24f, 1.08f, 0.36f};
            s.fists = 0.7f;
        });
}

Stance duckingLow()
{
    auto stance = ducking();
    stance.hips.y -= 0.1f;
    stance.hips.z -= 0.04f;
    stance.chestLean += 0.12f;
    return stance;
}

Stance armsKnockedWide()
{
    auto stance = struckInTheChest(0.3f);
    stance.leftHand = {0.46f, 1.02f, 0.2f};
    stance.rightHand = {-0.46f, 0.98f, 0.14f};
    return stance;
}

Stance kneeUp()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.1f, -0.1f, -0.12f};
            s.hipTurn = -0.35f;
            s.chestTurn = -0.45f;
            s.chestLean = 0.05f;
            s.leftFoot = {.place = {-0.05f, 0.52f, -0.12f}, .lift = 0.35f};
        });
}

Stance leadKick()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.1f, -0.06f, 0.02f};
            s.hipTurn = -0.6f;
            s.hipLean = -0.2f;
            s.chestTurn = -0.6f;
            s.chestLean = -0.1f;
            s.leftHand = {0.26f, 1.2f, 0.3f};
            s.rightHand = {-0.12f, 1.24f, 0.32f};
            s.leftFoot = {.place = {-0.05f, 0.92f, 0.42f}, .lift = -1.25f};
        });
}

Stance rearKneeUp()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.09f, -0.08f, 0.1f};
            s.hipTurn = 0.15f;
            s.chestTurn = -0.1f;
            s.chestLean = 0.08f;
            s.rightFoot = {
                .place = {0.02f, 0.58f, 0.5f}, .turn = -0.7f, .lift = 0.3f};
        });
}

Stance rearKick()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.09f, -0.05f, 0.08f};
            s.hipTurn = 0.35f;
            s.hipLean = -0.25f;
            s.chestTurn = 0.05f;
            s.chestLean = -0.08f;
            s.leftHand = {0.24f, 1.24f, 0.32f};
            s.rightHand = {-0.3f, 1.02f, 0.16f};
            s.rightFoot = {
                .place = {0.1f, 0.98f, 1.02f}, .turn = -0.8f, .lift = -1.1f};
        });
}

Stance highRearKick()
{
    auto stance = rearKick();
    stance.rightFoot.place.y = 1.12f;
    stance.hipLean = -0.32f;
    return stance;
}

// Lying back in the air with one ankle held.
Stance swungByTheAnkle(float loose)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.2f * loose;
            s.chestTurn = 0.35f * loose;
            s.chestLean = 0.1f - 0.3f * loose;
            s.headNod = 0.3f;
            s.leftHand = {0.5f + 0.1f * loose, 1.5f, 0.12f};
            s.rightHand = {-0.48f, 1.62f - 0.2f * loose, 0.16f};
            s.leftElbow = {1.f, -0.4f, -0.5f};
            s.rightElbow = {-1.f, -0.4f, -0.5f};
            s.fists = 0.25f;
            s.leftFoot = {.place = {0.1f, 0.34f, -0.3f}, .lift = 0.5f};
            s.rightFoot = {
                .place = {0.1f, 0.06f, 0.38f}, .turn = -0.8f, .lift = 0.4f};
        });
}

Stance tucked()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestTurn = 0.f;
            s.chestLean = 0.55f;
            s.headNod = 0.35f;
            s.leftHand = {0.3f, 1.02f, 0.4f};
            s.rightHand = {-0.28f, 1.1f, 0.36f};
            s.fists = 0.5f;
            s.leftFoot = {.place = {0.02f, 0.46f, -0.08f}, .lift = 0.5f};
            s.rightFoot = {
                .place = {0.04f, 0.34f, 0.5f}, .turn = -0.6f, .lift = 0.5f};
        });
}

Stance againstTheWall(float after)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestTurn = 0.05f;
            s.chestLean = -0.06f + 0.24f * after;
            s.headNod = -0.12f + 0.6f * after;
            s.leftHand = {0.5f - 0.1f * after, 1.3f - 0.3f * after, 0.02f};
            s.rightHand = {-0.52f + 0.1f * after, 1.2f - 0.3f * after, 0.02f};
            s.leftElbow = {1.f, -0.5f, -0.1f};
            s.rightElbow = {-1.f, -0.5f, -0.1f};
            s.fists = 0.2f;
            s.leftFoot = {.place = {0.06f, 0.1f, 0.02f}, .turn = 0.2f, .lift = 0.4f};
            s.rightFoot = {
                .place = {0.02f, 0.22f, 0.62f}, .turn = -0.5f, .lift = 0.4f};
        });
}

Stance reachingForTheGround()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.1f, 0.f};
            s.chestLean = 0.25f;
            s.leftHand = {0.46f, 1.35f, 0.25f};
            s.rightHand = {-0.46f, 1.3f, 0.12f};
            s.leftElbow = {1.f, -0.5f, -0.3f};
            s.rightElbow = {-1.f, -0.5f, -0.3f};
            s.fists = 0.2f;
            s.leftFoot.lift = 0.35f;
            s.rightFoot.lift = 0.5f;
        });
}

Stance landedLow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.5f, 0.02f};
            s.hipTurn = -0.35f;
            s.hipLean = 0.35f;
            s.chestTurn = -0.2f;
            s.chestLean = 0.55f;
            s.headNod = 0.1f;
            s.leftHand = {0.36f, 0.52f, 0.5f};
            s.rightHand = {-0.42f, 0.62f, 0.f};
            s.leftElbow = {1.f, 0.f, -0.3f};
            s.rightElbow = {-1.f, 0.2f, -0.3f};
            s.fists = 0.3f;
            s.rightFoot.lift = 0.6f;
        });
}

Stance catching()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.02f, -0.2f, -0.02f};
            s.hipTurn = -0.2f;
            s.chestTurn = -0.1f;
            s.chestLean = 0.2f;
            s.leftHand = {0.1f, 1.1f, 0.48f};
            s.rightHand = {-0.08f, 1.04f, 0.46f};
            s.fists = 0.45f;
        });
}

Stance swinging()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.24f, -0.16f};
            s.hipTurn = 0.f;
            s.chestTurn = 0.f;
            s.chestLean = -0.12f;
            s.headNod = 0.12f;
            s.leftHand = {0.08f, 1.12f, 0.54f};
            s.rightHand = {-0.08f, 1.1f, 0.54f};
            s.fists = 0.75f;
        });
}

Stance lettingGo()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.04f, -0.12f, 0.1f};
            s.hipTurn = -0.6f;
            s.chestTurn = -0.9f;
            s.chestLean = 0.08f;
            s.leftHand = {-0.22f, 1.55f, 0.5f};
            s.rightHand = {-0.5f, 1.4f, 0.26f};
            s.fists = 0.2f;
            s.leftFoot.lift = 0.35f;
        });
}

Stance lowered()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.08f, 0.f};
            s.chestLean = 0.06f;
            s.leftHand = {0.24f, 1.06f, 0.34f};
            s.rightHand = {-0.22f, 1.02f, 0.26f};
            s.fists = 0.6f;
        });
}

Stance rearElbow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.04f, -0.17f, 0.14f};
            s.hipTurn = 0.4f;
            s.chestTurn = 0.85f;
            s.chestLean = 0.14f;
            s.rightHand = {0.16f, 1.38f, 0.26f};
            s.rightElbow = {-0.35f, 0.25f, 1.f};
            s.leftHand = {0.2f, 1.3f, 0.2f};
            s.rightFoot = {.turn = -0.4f, .lift = 0.55f};
        });
}

Stance leadElbow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.24f, 0.16f};
            s.hipTurn = -0.95f;
            s.chestTurn = -1.25f;
            s.chestLean = 0.16f;
            s.leftHand = {-0.2f, 1.26f, 0.2f};
            s.leftElbow = {0.35f, 0.f, 1.f};
            s.rightHand = {-0.18f, 1.24f, 0.12f};
            s.rightFoot.lift = 0.3f;
        });
}

Stance rearKnee()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.07f, -0.05f, 0.2f};
            s.hipTurn = 0.3f;
            s.hipLean = -0.22f;
            s.chestTurn = 0.1f;
            s.chestLean = 0.12f;
            s.leftHand = {0.2f, 1.18f, 0.34f};
            s.rightHand = {-0.26f, 1.06f, 0.2f};
            s.rightFoot = {
                .place = {0.06f, 0.6f, 0.5f}, .turn = -0.75f, .lift = 0.7f};
        });
}

Stance armsCrossed(float height)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.23f, -0.04f};
            s.hipTurn = -0.3f;
            s.chestTurn = -0.1f;
            s.chestLean = 0.24f;
            s.headNod = 0.12f;
            s.leftHand = {-0.1f, height, 0.4f};
            s.rightHand = {0.1f, height - 0.02f, 0.44f};
            s.leftElbow = {0.8f, -0.8f, 0.f};
            s.rightElbow = {-0.8f, -0.8f, 0.f};
        });
}

Stance crouched(const Stance::Foot& rightFoot, float turn)
{
    return changed(
        [&](Stance& s)
        {
            s.hips = {0.06f, -0.46f, 0.06f};
            s.hipTurn = turn;
            s.chestTurn = turn * 1.2f;
            s.chestLean = 0.5f;
            s.leftHand = {0.3f, 0.86f, 0.42f};
            s.rightHand = {-0.36f, 0.88f, 0.16f};
            s.fists = 0.6f;
            s.leftFoot.lift = 0.45f;
            s.rightFoot = rightFoot;
        });
}

Stance sweepCoiled()
{
    return crouched({.place = {-0.22f, 0.02f, -0.02f}, .turn = -0.1f}, -0.6f);
}

Stance sweeping()
{
    return crouched({.place = {0.16f, 0.03f, 0.9f}, .turn = -0.9f, .lift = -0.2f},
                    0.35f);
}

Stance swept()
{
    return crouched({.place = {0.5f, 0.02f, 0.6f}, .turn = -0.9f}, 0.8f);
}

Stance hopping()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, 0.13f, 0.02f};
            s.hipTurn = -0.3f;
            s.chestLean = 0.3f;
            s.leftHand = {0.34f, 1.42f, 0.34f};
            s.rightHand = {-0.34f, 1.36f, 0.24f};
            s.fists = 0.7f;
            s.leftFoot = {.place = {0.f, 0.42f, -0.1f}, .lift = 0.5f};
            s.rightFoot = {.place = {0.f, 0.44f, 0.16f}, .lift = 0.6f};
        });
}

// One leg taken from under them, arms thrown wide.
Stance legTaken()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.1f, -0.24f, -0.1f};
            s.chestTurn = 0.25f;
            s.chestLean = 0.3f;
            s.chestSide = 0.28f;
            s.leftHand = {0.46f, 1.3f, 0.3f};
            s.rightHand = {-0.46f, 1.42f, 0.1f};
            s.fists = 0.4f;
            s.leftFoot = {.place = {-0.2f, 0.16f, -0.12f}, .lift = 0.4f};
        });
}

Stance running(float arms)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.07f, 0.03f};
            s.hipTurn = 0.16f * arms;
            s.chestTurn = -0.3f * arms;
            s.chestLean = 0.26f;
            s.leftHand = {0.2f, 1.1f + 0.1f * arms, 0.14f + 0.24f * arms};
            s.rightHand = {-0.2f, 1.1f - 0.1f * arms, 0.14f - 0.24f * arms};
            s.leftElbow = {0.3f, -0.7f, -1.f};
            s.rightElbow = {-0.3f, -0.7f, -1.f};
            s.fists = 0.7f;
            s.leftFoot = {.turn = 0.05f, .lift = 0.15f};
            s.rightFoot = {.turn = 0.05f, .lift = 0.15f};
        });
}

Stance leaping()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = -0.4f;
            s.chestTurn = -0.8f;
            s.chestLean = 0.1f;
            s.leftHand = {0.3f, 1.3f, 0.42f};
            s.rightHand = {-0.3f, 1.66f, 0.05f};
            s.rightElbow = {-1.f, 0.2f, -0.3f};
            s.leftFoot = {.place = {0.f, 0.34f, 0.04f}, .lift = 0.2f};
            s.rightFoot = {
                .place = {0.04f, 0.26f, -0.1f}, .turn = -0.3f, .lift = 0.8f};
        });
}

Stance landingWithABlow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.02f, -0.3f, 0.06f};
            s.hipTurn = 0.1f;
            s.chestTurn = 0.45f;
            s.chestLean = 0.3f;
            s.rightHand = {-0.04f, 1.3f, 0.6f};
            s.leftHand = {0.2f, 1.2f, 0.3f};
        });
}

Stance grabbing()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.02f, -0.15f, 0.06f};
            s.hipTurn = 0.f;
            s.chestTurn = 0.2f;
            s.chestLean = 0.18f;
            s.leftHand = {0.18f, 1.3f, 0.46f};
            s.rightHand = {-0.06f, 1.36f, 0.6f};
            s.fists = 0.5f;
        });
}

// Turned in under the arm, hips below the other's.
Stance loaded()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.03f, -0.32f, -0.1f};
            s.hipTurn = 0.f;
            s.hipLean = 0.2f;
            s.chestTurn = 0.1f;
            s.chestLean = 0.35f;
            s.leftHand = {-0.06f, 1.12f, 0.36f};
            s.rightHand = {-0.34f, 1.3f, 0.12f};
            s.fists = 0.8f;
            s.leftFoot.turn = 0.15f;
            s.rightFoot.turn = 0.3f;
        });
}

Stance heaving()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.14f, -0.16f};
            s.hipTurn = 0.25f;
            s.hipLean = 0.5f;
            s.chestTurn = 0.6f;
            s.chestLean = 0.7f;
            s.headNod = 0.1f;
            s.leftHand = {0.12f, 0.95f, 0.56f};
            s.rightHand = {-0.02f, 1.1f, 0.6f};
            s.fists = 0.8f;
            s.leftFoot.turn = 0.15f;
            s.rightFoot = {.turn = 0.3f, .lift = 0.3f};
        });
}

// Rolling over the other's back, legs flying up behind.
Stance overTheHip()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.hipLean = 0.f;
            s.chestTurn = 0.2f;
            s.chestLean = 0.6f;
            s.headNod = 0.3f;
            s.leftHand = {0.5f, 1.16f, 0.34f};
            s.rightHand = {-0.2f, 1.3f, 0.6f};
            s.fists = 0.3f;
            s.leftFoot = {.place = {0.1f, 0.12f, -0.6f}, .lift = 0.7f};
            s.rightFoot = {
                .place = {-0.02f, 0.3f, 0.1f}, .turn = -0.4f, .lift = 0.7f};
        });
}

Stance onHandsAndKnee(float sunk)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.5f - 0.06f * sunk, 0.f};
            s.hipTurn = -0.2f;
            s.hipLean = 0.5f + 0.1f * sunk;
            s.chestTurn = -0.1f;
            s.chestLean = 0.75f + 0.1f * sunk;
            s.headNod = 0.35f * sunk;
            s.leftHand = {0.3f, 0.16f, 0.62f};
            s.rightHand = {-0.34f, 0.18f, 0.5f};
            s.leftElbow = {1.f, 0.1f, -0.4f};
            s.rightElbow = {-1.f, 0.1f, -0.4f};
            s.fists = 0.15f;
            s.rightFoot.lift = 0.9f;
        });
}

// Upright to get the air back, hands low.
Stance winded()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.12f, 0.f};
            s.chestLean = 0.26f;
            s.headNod = 0.02f;
            s.leftHand = {0.26f, 1.02f, 0.34f};
            s.rightHand = {-0.24f, 0.98f, 0.28f};
            s.fists = 0.5f;
        });
}

using StanceTrack = MotionTrack<Stance>;

StanceTrack vesperExchange()
{
    auto track = StanceTrack {onGuard()};
    track.add(1.3, lowered(), 0.5f)
        .add(2.7, onGuard(), 0.5f)
        .add(3.7, gathered(), 0.3f)
        .strike(4.0, leadPunch(1.6f))
        .add(4.18, onGuard(), 0.4f)
        .strike(4.42, rearPunch(1.2f))
        .add(4.62, gathered(), 0.6f)
        .add(4.84, duckingLow(), 0.2f)
        .add(5.03, duckingLow(), 0.2f)
        .strike(5.2, leadPunch(1.16f))
        .add(5.42, onGuard(), 0.5f)
        .add(5.66, guardingLead(1.4f))
        .add(5.84, gathered(), 0.5f)
        .add(6.05, guardingOutside(1.06f))
        .add(6.22, gathered(), 0.3f)
        .strike(6.45, rearPunch(1.56f))
        .add(6.65, guardingLead(1.28f), 0.4f)
        .add(6.86, struckInTheChest(0.35f), 0.4f)
        .strike(6.94, struckInTheChest(1.1f), 1.4f)
        .add(7.3, lowered(), 0.5f)
        .add(7.52, gathered(), 0.4f)
        .add(7.72, kneeUp(), 0.7f)
        .strike(7.92, leadKick(), 1.6f)
        .add(8.02, leadKick())
        .add(8.2, kneeUp(), 0.7f)
        .add(8.46, onGuard(), 0.2f)
        .add(9.3, lowered(), 0.4f)
        .add(10.6, onGuard(), 0.4f)
        .add(11.2, lowered(), 0.3f)
        .add(11.9, onGuard());
    return track;
}

StanceTrack wardenExchange()
{
    auto track = StanceTrack {onGuard()};
    track.add(1.7, lowered(), 0.5f)
        .add(3.1, onGuard(), 0.5f)
        .add(3.85, gathered(), 0.3f)
        .add(4.01, guardingOutside(1.62f))
        .add(4.22, onGuard(), 0.5f)
        .add(4.43, guardingLead(1.18f))
        .add(4.62, gathered(), 0.3f)
        .strike(4.86, leadHook(), 1.5f)
        .add(5.02, leadHook(), 0.3f)
        .add(5.19, struckInTheChest(0.2f))
        .add(5.3, struckInTheChest(0.8f), 0.2f)
        .add(5.48, gathered(), 0.4f)
        .strike(5.66, rearPunch(1.46f))
        .add(5.84, gathered(), 0.5f)
        .strike(6.05, leadPunch(1.1f), 1.5f)
        .add(6.24, onGuard(), 0.5f)
        .add(6.45, guardingLead(1.56f))
        .add(6.66, gathered(), 0.4f)
        .strike(6.92, rearPunch(1.24f))
        .add(7.2, onGuard(), 0.4f)
        .add(7.6, gathered(), 0.3f)
        .add(7.91, guardingOutside(1.1f), 0.2f)
        .add(8.06, struckInTheChest(1.3f), 0.3f)
        .add(8.7, lowered(), 0.4f)
        .add(9.6, onGuard(), 0.4f)
        .add(10.9, lowered(), 0.4f)
        .add(11.9, onGuard());
    return track;
}

StanceTrack vesperThrown()
{
    auto track = StanceTrack {};
    track.add(24.0, onGuard())
        .add(24.7, lowered(), 0.5f)
        .add(25.2, gathered(), 0.3f)
        .add(25.5, rearKneeUp(), 0.7f)
        .strike(25.72, rearKick(), 1.6f)
        .add(26.0, rearKick(), 0.3f)
        .add(26.5, swungByTheAnkle(0.2f), 0.5f)
        .add(27.2, swungByTheAnkle(1.f), 0.4f)
        .add(27.8, swungByTheAnkle(0.6f), 0.6f)
        .add(28.2, tucked(), 0.3f)
        .strike(28.8, againstTheWall(0.f), 1.3f)
        .add(29.12, againstTheWall(1.f), 0.4f)
        .add(29.6, reachingForTheGround(), 0.4f)
        .add(29.98, reachingForTheGround(), 0.3f)
        .add(30.2, landedLow(), 0.1f)
        .add(30.75, landedLow(), 0.1f)
        .add(31.4, lowered(), 0.4f)
        .add(33.0, onGuard(), 0.3f)
        .add(34.0, lowered(), 0.3f)
        .add(35.4, onGuard());
    return track;
}

StanceTrack wardenThrowing()
{
    auto track = StanceTrack {};
    track.add(24.0, onGuard())
        .add(24.9, lowered(), 0.5f)
        .add(25.45, onGuard(), 0.4f)
        .add(25.74, catching(), 0.2f)
        .add(26.1, swinging(), 0.4f)
        .add(27.6, swinging(), 0.2f)
        .add(27.86, lettingGo(), 0.7f)
        .add(28.3, lowered(), 0.3f)
        .add(30.6, lowered(), 0.2f)
        .add(31.8, onGuard(), 0.4f)
        .add(33.6, lowered(), 0.3f)
        .add(35.2, onGuard());
    return track;
}

StanceTrack vesperPressing()
{
    auto track = StanceTrack {};
    track.add(12.0, onGuard())
        .add(12.6, lowered(), 0.5f)
        .add(13.2, onGuard(), 0.4f)
        .add(13.62, guardingLead(1.46f))
        .add(13.78, gathered(), 0.4f)
        .strike(13.98, rearElbow(), 1.6f)
        .add(14.16, onGuard(), 0.4f)
        .add(14.36, armsCrossed(1.04f))
        .add(14.58, gathered(), 0.3f)
        .strike(14.8, leadElbow(), 1.5f)
        .add(14.94, leadElbow(), 0.2f)
        .add(15.18, onGuard(), 0.4f)
        .add(15.4, crouched({}, -0.4f), 0.2f)
        .add(15.62, hopping(), 0.2f)
        .add(15.86, crouched({}, -0.3f), 0.3f)
        .add(16.06, rearKneeUp(), 0.7f)
        .strike(16.3, rearKnee(), 1.5f)
        .add(16.4, rearKnee(), 0.1f)
        .add(16.68, onGuard(), 0.4f)
        .add(16.95, ducking(), 0.3f)
        .add(17.22, sweepCoiled(), 0.5f)
        .add(17.5, sweeping(), 1.f)
        .add(17.72, swept(), 0.3f)
        .add(18.06, onGuard(), 0.3f)
        .add(18.18, gathered(), 0.3f)
        .strike(18.38, leadPunch(1.58f))
        .add(18.55, onGuard(), 0.4f)
        .add(18.74, guardingLead(1.44f))
        .add(18.98, onGuard(), 0.4f)
        .add(19.45, gathered(), 0.3f)
        .add(19.74, rearKneeUp(), 0.8f)
        .strike(clashSeconds, highRearKick(), 1.7f)
        .add(20.1, highRearKick(), 0.2f)
        .add(20.32, rearKneeUp(), 0.6f)
        .add(20.66, struckInTheChest(0.4f), 0.3f)
        .add(21.3, winded(), 0.4f)
        .add(22.5, onGuard(), 0.4f)
        .add(23.2, lowered(), 0.3f)
        .add(24.0, onGuard());
    return track;
}

StanceTrack wardenPressing()
{
    auto track = StanceTrack {};
    track.add(12.0, onGuard())
        .add(12.8, lowered(), 0.4f)
        .add(13.36, gathered(), 0.3f)
        .strike(13.62, rearPunch(1.5f))
        .add(13.8, onGuard(), 0.5f)
        .add(13.98, guardingLead(1.5f))
        .add(14.14, rearKneeUp(), 0.7f)
        .strike(14.36, rearKnee(), 1.5f)
        .add(14.44, rearKnee(), 0.2f)
        .add(14.62, armsKnockedWide(), 0.3f)
        .add(14.84, armsKnockedWide(), 0.2f)
        .add(14.94, struckInTheChest(1.3f), 0.2f)
        .add(15.18, gathered(), 0.4f)
        .add(15.38, sweepCoiled(), 0.5f)
        .add(15.62, sweeping(), 1.f)
        .add(15.82, swept(), 0.4f)
        .add(16.1, gathered(), 0.4f)
        .add(16.3, armsCrossed(1.1f))
        .add(16.44, struckInTheChest(0.9f), 0.3f)
        .add(16.72, gathered(), 0.4f)
        .strike(16.95, leadHook(), 1.5f)
        .add(17.1, leadHook(), 0.3f)
        .add(17.36, onGuard(), 0.4f)
        .add(17.5, onGuard())
        .add(17.68, legTaken(), 0.3f)
        .add(18.1, crouched({}, -0.4f), 0.4f)
        .add(18.38, guardingOutside(1.58f))
        .add(18.54, gathered(), 0.4f)
        .strike(18.74, rearPunch(1.48f))
        .add(18.98, onGuard(), 0.4f)
        .add(19.5, lowered(), 0.3f)
        .add(19.88, armsCrossed(1.36f), 0.1f)
        .add(20.02, armsCrossed(1.36f))
        .add(20.18, struckInTheChest(1.1f), 0.3f)
        .add(20.75, lowered(), 0.4f)
        .add(21.7, onGuard(), 0.4f)
        .add(22.8, lowered(), 0.4f)
        .add(24.0, onGuard());
    return track;
}

StanceTrack vesperCountering()
{
    auto track = StanceTrack {};
    track.add(36.0, onGuard()).add(36.32, gathered(), 0.3f);

    for (int stride = 0; stride < 5; ++stride)
        track.add(
            36.68 + 0.32 * stride, running(stride % 2 == 0 ? 1.f : -1.f), 0.2f);

    track.add(38.16, running(1.f), 0.3f)
        .add(38.46, crouched({}, -0.5f), 0.4f)
        .add(38.78, leaping(), 0.4f)
        .add(39.0, leaping(), 0.4f)
        .strike(39.16, landingWithABlow(), 1.5f)
        .add(39.42, landingWithABlow(), 0.3f)
        .add(39.78, loaded(), 0.4f)
        .add(39.9, loaded(), 0.4f)
        .add(40.26, heaving(), 0.8f)
        .add(40.5, heaving(), 0.2f)
        .add(41.1, lowered(), 0.4f)
        .add(41.8, onGuard(), 0.3f)
        .add(42.8, winded(), 0.4f)
        .add(44.2, onGuard(), 0.3f)
        .add(45.0, lowered(), 0.3f)
        .add(groupFrom, onGuard());
    return track;
}

StanceTrack wardenCountering()
{
    auto track = StanceTrack {};
    track.add(36.0, onGuard())
        .add(36.6, lowered(), 0.4f)
        .add(37.1, running(0.5f), 0.4f)
        .add(37.6, running(-0.5f), 0.4f)
        .add(38.1, running(0.4f), 0.4f)
        .add(38.6, onGuard(), 0.4f)
        .add(39.0, guardingLead(1.5f), 0.4f)
        .add(39.24, grabbing(), 0.2f)
        .add(39.6, grabbing(), 0.3f)
        .add(39.9, reachingForTheGround(), 0.5f)
        .add(40.2, overTheHip(), 0.5f)
        .add(40.6, tucked(), 0.4f)
        .strike(eastHit, againstTheWall(0.f), 1.3f)
        .add(41.32, againstTheWall(1.f), 0.4f)
        .add(41.8, reachingForTheGround(), 0.4f)
        .add(42.18, reachingForTheGround(), 0.3f)
        .add(42.38, onHandsAndKnee(1.f), 0.1f)
        .add(43.1, onHandsAndKnee(0.6f), 0.2f)
        .add(43.9, winded(), 0.4f)
        .add(44.9, lowered(), 0.3f)
        .add(groupFrom, onGuard());
    return track;
}

// Whatever turns a blow starts at the hips and reaches the hands last.
Stance overlapped(const StanceTrack& track, double time)
{
    constexpr auto hipsLead = 0.06;
    constexpr auto chestLeads = 0.03;
    constexpr auto headLeads = 0.045;

    auto stance = track.at(time);
    auto hips = track.at(time + hipsLead);
    auto chest = track.at(time + chestLeads);
    auto head = track.at(time + headLeads);

    stance.hips = hips.hips;
    stance.hipTurn = hips.hipTurn;
    stance.hipLean = hips.hipLean;
    stance.chestTurn = chest.chestTurn;
    stance.chestLean = chest.chestLean;
    stance.chestSide = chest.chestSide;
    stance.headTurn = head.headTurn;
    stance.headNod = head.headNod;
    return stance;
}

// --- Paths -----------------------------------------------------------------

Footing onTheGround(Vec3 place, float heading)
{
    place.y = groundAt(place);
    return {.position = place, .heading = heading};
}

// Face to face over a point between them.
Footing acrossFrom(int fighter, const Vec3& middle, float distance, float turn)
{
    auto away = Vec3 {std::sin(turn), 0.f, std::cos(turn)} * distance;
    auto isVesper = fighter == vesper;
    return onTheGround(middle + (isVesper ? away : away * -1.f),
                       isVesper ? turn + pi : turn);
}

// They circle a point between them, close in, and circle back.
Footing circlingAt(int fighter, double time)
{
    static const auto distance = MotionTrack<float> {1.f}
                                     .add(0.4, 1.f)
                                     .add(2.2, 1.14f, 0.5f)
                                     .add(3.5, 1.02f, 0.5f)
                                     .add(3.94, 0.54f, 0.2f)
                                     .add(5.2, 0.51f)
                                     .add(6.92, 0.49f)
                                     .add(7.4, 0.58f, 0.3f)
                                     .add(7.95, 0.53f)
                                     .add(8.7, 1.12f, 0.4f)
                                     .add(10.2, 1.12f, 0.5f)
                                     .add(11.5, 1.f);
    static const auto angle = MotionTrack<float> {0.f}
                                  .add(0.4, 0.f)
                                  .add(3.4, 0.95f, 0.6f)
                                  .add(5.2, 1.15f, 0.2f)
                                  .add(6.9, 0.9f, 0.4f)
                                  .add(8.2, 0.85f, 0.3f)
                                  .add(11.5, 0.f);
    static const auto middle = MotionTrack<Vec3> {Vec3 {}}
                                   .add(3.6, Vec3 {})
                                   .add(5.3, {-0.14f, 0.f, -0.1f}, 0.5f)
                                   .add(6.9, {0.1f, 0.f, 0.08f}, 0.3f)
                                   .add(8.3, {-0.16f, 0.f, -0.12f}, 0.3f)
                                   .add(11.5, Vec3 {});

    return acrossFrom(fighter, middle.at(time), distance.at(time), angle.at(time));
}

// In close for elbows and knees, out for the kick, and back to where they began.
Footing pressingAt(int fighter, double time)
{
    static const auto distance = MotionTrack<float> {}
                                     .add(12.1, 1.f)
                                     .add(13.0, 0.9f, 0.5f)
                                     .add(13.6, 0.54f, 0.5f)
                                     .add(14.0, 0.39f, 0.2f)
                                     .add(14.36, 0.47f)
                                     .add(14.8, 0.36f, 0.2f)
                                     .add(15.25, 0.5f)
                                     .add(15.75, 0.49f)
                                     .add(16.3, 0.4f, 0.2f)
                                     .add(16.9, 0.52f, 0.2f)
                                     .add(17.6, 0.48f)
                                     .add(18.2, 0.56f, 0.2f)
                                     .add(18.74, 0.53f)
                                     .add(19.4, 0.68f)
                                     .add(clashSeconds, 0.61f)
                                     .add(20.7, 1.2f, 0.3f)
                                     .add(21.5, 1.28f)
                                     .add(23.4, 1.f);
    static const auto angle = MotionTrack<float> {}
                                  .add(12.1, 0.f)
                                  .add(13.6, -0.45f, 0.7f)
                                  .add(14.8, -0.85f, 0.6f)
                                  .add(16.3, -1.1f, 0.5f)
                                  .add(18.2, -0.8f, 0.4f)
                                  .add(clashSeconds, -0.5f, 0.2f)
                                  .add(21.2, -0.6f, 0.3f)
                                  .add(23.4, 0.f);
    static const auto middle = MotionTrack<Vec3> {}
                                   .add(12.4, Vec3 {})
                                   .add(14.9, {0.12f, 0.f, -0.1f}, 0.4f)
                                   .add(16.3, {0.3f, 0.f, -0.3f}, 0.4f)
                                   .add(17.6, {-0.05f, 0.f, 0.05f}, 0.4f)
                                   .add(clashSeconds, {0.1f, 0.f, -0.12f}, 0.2f)
                                   .add(23.2, Vec3 {});

    return acrossFrom(fighter, middle.at(time), distance.at(time), angle.at(time));
}

constexpr auto vesperLifted = 26.1;
constexpr auto letGo = 27.8;
constexpr auto dropped = 29.2;
constexpr auto landed = 30.0;
constexpr auto swingRadius = 1.18f;
constexpr auto throwerPlace = Vec3 {0.f, 0.f, -0.58f};
constexpr auto wallPlace = Vec3 {-5.83f, 3.2f, 0.f};
constexpr auto landingPlace = Vec3 {-4.6f, 0.f, 0.05f};

// The Warden's turn with Vesper in hand: once round to the right.
float swingTurnAt(double time)
{
    auto into = static_cast<float>(
        std::clamp((time - vesperLifted) / (letGo - vesperLifted), 0.0, 1.0));
    return -2.f * pi * std::pow(into, 1.45f);
}

Footing throwerAt(double time)
{
    static const auto place = MotionTrack<Vec3> {}
                                  .add(24.2, {0.f, 0.f, -1.f})
                                  .add(25.6, throwerPlace)
                                  .add(28.6, throwerPlace)
                                  .add(30.2, {0.05f, 0.f, -0.7f}, 0.3f)
                                  .add(34.6, {0.f, 0.f, -1.f});
    static const auto after = MotionTrack<float> {}
                                  .add(27.8, 0.f)
                                  .add(28.15, -0.5f, 0.6f)
                                  .add(28.9, -1.2f)
                                  .add(31.2, -1.35f, 0.2f)
                                  .add(34.6, 0.f);

    return onTheGround(place.at(time), swingTurnAt(time) + after.at(time));
}

Footing thrownWalkAt(double time)
{
    static const auto place =
        MotionTrack<Vec3> {}
            .add(24.2, {0.f, 0.f, 1.f})
            .add(25.45, throwerPlace + Vec3 {0.f, 0.f, swingRadius})
            .add(27.0, throwerPlace + Vec3 {0.f, 0.f, swingRadius});
    static const auto back = MotionTrack<Vec3> {}
                                 .add(30.9, landingPlace)
                                 .add(31.7, {-3.9f, 0.f, 0.25f}, 1.f)
                                 .add(33.6, {-1.f, 0.f, 0.9f}, 0.9f)
                                 .add(34.7, {0.f, 0.f, 1.f});
    static const auto heading = MotionTrack<float> {}
                                    .add(30.9, pi * 0.5f)
                                    .add(32.0, 1.72f, 0.4f)
                                    .add(34.7, pi);

    if (time < letGo)
        return onTheGround(place.at(time), pi);

    return onTheGround(back.at(time), heading.at(time));
}

Placement heldPlacement(double time)
{
    static const auto pitch = MotionTrack<float> {}
                                  .add(vesperLifted, 0.f)
                                  .add(26.7, -1.32f, 0.2f)
                                  .add(letGo, -1.2f);
    static const auto height = MotionTrack<float> {}
                                   .add(vesperLifted, 0.f)
                                   .add(26.7, 0.16f, 0.3f)
                                   .add(27.4, 0.1f, 0.2f)
                                   .add({.time = letGo, .strike = 2.6f}, 0.5f);

    auto turn = swingTurnAt(time);
    auto place =
        throwerPlace + Vec3 {std::sin(turn), 0.f, std::cos(turn)} * swingRadius;
    place.y = height.at(time);
    return {.position = place, .heading = turn + pi, .pitch = pitch.at(time)};
}

// Vesper's run up the crates and her leap from them, and the Warden over her hip.
constexpr auto onLowCrates = 38.12;
constexpr auto onHighCrates = 38.42;
constexpr auto leaps = 38.58;
constexpr auto leapLands = 39.14;
constexpr auto grabbed = 39.24;
constexpr auto heaved = 39.86;
constexpr auto overHip = 40.42;
constexpr auto wardenDropped = 41.4;
constexpr auto wardenLanded = 42.2;
constexpr auto leapFrom = Vec3 {5.2f, 0.694f, 2.45f};
constexpr auto leapTo = Vec3 {4.02f, 0.f, 0.12f};
constexpr auto throwFrom = Vec3 {3.56f, 0.f, 0.04f};
constexpr auto grabPlace = Vec3 {3.08f, 0.f, 0.f};
constexpr auto eastPlace = Vec3 {5.79f, 3.2f, 0.f};
constexpr auto wardenLandsAt = Vec3 {4.55f, 0.f, -0.05f};

Footing runUpAt(double time)
{
    static const auto run = MotionTrack<Vec3> {}
                                .add(36.3, {0.f, 0.f, 1.f})
                                .add(36.95, {1.05f, 0.f, 2.35f}, 1.f)
                                .add(37.45, {3.05f, 0.f, 4.25f}, 1.f)
                                .add(37.82, {4.75f, 0.f, 4.45f}, 1.f)
                                .add(onLowCrates, lowCrates, 1.f)
                                .add(onHighCrates, highCrates, 1.f)
                                .add(leaps, leapFrom, 1.f);
    static const auto back = MotionTrack<Vec3> {}
                                 .add(leapLands, leapTo)
                                 .add(39.8, throwFrom, 0.2f)
                                 .add(41.3, throwFrom)
                                 .add(42.6, {2.5f, 0.f, 0.35f}, 0.8f)
                                 .add(44.6, {0.f, 0.f, 1.f});
    static const auto heading = MotionTrack<float> {}
                                    .add(36.2, pi)
                                    .add(36.75, 0.85f, 0.4f)
                                    .add(37.45, 1.15f, 0.7f)
                                    .add(37.85, 2.3f, 0.9f)
                                    .add(onLowCrates, pi, 0.5f)
                                    .add(leaps, pi + 0.4f, 0.5f)
                                    .add(leapLands, 1.5f * pi, 0.4f)
                                    .add(39.4, 1.55f * pi, 0.3f)
                                    .add(39.82, 2.5f * pi)
                                    .add(42.0, 2.5f * pi)
                                    .add(44.6, 3.f * pi);

    if (time >= leapLands)
        return onTheGround(back.at(time), heading.at(time));

    if (time >= leaps)
        return {.position = ballisticArc(leapFrom,
                                         leapTo,
                                         static_cast<float>(leapLands - leaps),
                                         static_cast<float>(time - leaps)),
                .heading = heading.at(time)};

    auto place = run.at(time);
    place.y = std::max(place.y, groundAt(place));
    return {.position = place, .heading = heading.at(time)};
}

Footing chasingAt(double time)
{
    static const auto chase = MotionTrack<Vec3> {}
                                  .add(36.5, {0.f, 0.f, -1.f})
                                  .add(37.6, {1.3f, 0.f, -0.3f}, 0.9f)
                                  .add(38.8, grabPlace);
    static const auto back = MotionTrack<Vec3> {}
                                 .add(43.4, wardenLandsAt)
                                 .add(44.6, {2.3f, 0.f, -0.75f}, 1.f)
                                 .add(45.4, {0.f, 0.f, -1.f});
    static const auto heading = MotionTrack<float> {}
                                    .add(36.2, 0.f)
                                    .add(37.4, 0.7f, 0.5f)
                                    .add(38.6, 1.25f, 0.4f)
                                    .add(39.1, 0.5f * pi);
    static const auto headingBack = MotionTrack<float> {}
                                        .add(43.2, -0.5f * pi)
                                        .add(44.4, -1.35f, 0.5f)
                                        .add(45.4, 0.f);

    return time < overHip ? onTheGround(chase.at(time), heading.at(time))
                          : onTheGround(back.at(time), headingBack.at(time));
}

Placement hippedPlacement(double time)
{
    static const auto place =
        MotionTrack<Vec3> {}
            .add(heaved, grabPlace)
            .add(40.12, {3.34f, 0.52f, 0.02f}, 0.9f)
            .add({.time = overHip, .strike = 1.8f}, {4.19f, 1.f, 0.03f});
    static const auto pitch = MotionTrack<float> {}
                                  .add(heaved, 0.f)
                                  .add(40.14, 1.05f, 1.f)
                                  .add(overHip, 2.75f, 1.f);
    return {
        .position = place.at(time), .heading = 0.5f * pi, .pitch = pitch.at(time)};
}

// From a throw to a wall, down it and to the ground.
struct Hurl
{
    Placement from;
    double thrown = 0.0;
    double hit = 0.0;
    double drops = 0.0;
    double lands = 0.0;
    Vec3 wall;
    Vec3 ground;
    float outward = 1.f;
    float headingAtWall = 0.f;
    float upright = 0.f;
};

Placement hurledPlacement(const Hurl& hurl, double time)
{
    auto landing = hurl.upright - 0.06f;

    if (time < hurl.hit)
    {
        auto seconds = static_cast<float>(hurl.hit - hurl.thrown);
        auto into = static_cast<float>(time - hurl.thrown);
        auto amount = std::clamp(into / seconds, 0.f, 1.f);
        return {.position =
                    ballisticArc(hurl.from.position, hurl.wall, seconds, into),
                .heading = std::lerp(hurl.from.heading,
                                     hurl.headingAtWall,
                                     smoothly(hurl.thrown, hurl.hit, time)),
                .pitch = std::lerp(hurl.from.pitch, landing, amount)};
    }

    auto onWallAt = [&](double at) -> Placement
    {
        auto slid = smoothly(hurl.hit + 0.1, hurl.drops + 0.2, at);
        auto rebound = 0.05f * smoothly(hurl.hit, hurl.hit + 0.12, at);
        return {.position =
                    hurl.wall + Vec3 {hurl.outward * rebound, -0.05f * slid, 0.f},
                .heading = hurl.headingAtWall,
                .pitch = landing + 0.16f * slid};
    };

    if (time < hurl.drops)
        return onWallAt(time);

    auto start = onWallAt(hurl.drops);
    auto ground = onTheGround(hurl.ground, 0.f).position;
    return {.position = ballisticArc(start.position,
                                     ground,
                                     static_cast<float>(hurl.lands - hurl.drops),
                                     static_cast<float>(time - hurl.drops)),
            .heading = hurl.headingAtWall,
            .pitch = std::lerp(
                start.pitch, hurl.upright, smoothly(hurl.drops, hurl.lands, time))};
}

const Hurl& westHurl()
{
    static const auto hurl = Hurl {.from = heldPlacement(letGo),
                                   .thrown = letGo,
                                   .hit = westHit,
                                   .drops = dropped,
                                   .lands = landed,
                                   .wall = wallPlace,
                                   .ground = landingPlace,
                                   .outward = 1.f,
                                   .headingAtWall = -1.5f * pi,
                                   .upright = -2.f * pi};
    return hurl;
}

const Hurl& eastHurl()
{
    static const auto hurl = Hurl {.from = hippedPlacement(overHip),
                                   .thrown = overHip,
                                   .hit = eastHit,
                                   .drops = wardenDropped,
                                   .lands = wardenLanded,
                                   .wall = eastPlace,
                                   .ground = wardenLandsAt,
                                   .outward = -1.f,
                                   .headingAtWall = -0.5f * pi,
                                   .upright = 2.f * pi};
    return hurl;
}

constexpr auto flights = std::array {Flight {vesper, vesperLifted, landed},
                                     Flight {vesper, leaps, leapLands, 0.12},
                                     Flight {warden, heaved, wardenLanded, 0.2}};

float airborneAt(int fighter, double time)
{
    auto raisedBy = [=](const Flight& flight)
    {
        auto isFlying =
            fighter == flight.fighter && time >= flight.from && time < flight.to;
        return isFlying ? smoothly(flight.from, flight.from + flight.rising, time)
                        : 0.f;
    };

    auto airborne = 0.f;

    for (const auto& flight: flights)
        airborne = std::max(airborne, raisedBy(flight));

    for (const auto& flight: groupFlights(fighter))
        airborne = std::max(airborne, raisedBy(flight));

    return airborne;
}

Footing pathOf(int fighter, double time)
{
    if (isIn(grouping, time))
    {
        auto placement = groupPlacementAt(fighter, time);
        return {.position = placement.position, .heading = placement.heading};
    }

    if (fighter > warden)
        return doorwayOf(fighter);

    if (isIn(exchange, time))
        return circlingAt(fighter, time);

    if (isIn(pressing, time))
        return pressingAt(fighter, time);

    if (isIn(throwing, time))
        return fighter == vesper ? thrownWalkAt(time) : throwerAt(time);

    if (isIn(countering, time))
        return fighter == vesper ? runUpAt(time) : chasingAt(time);

    return fighter == vesper ? onTheGround({0.f, 0.f, 1.f}, pi)
                             : onTheGround({0.f, 0.f, -1.f}, 0.f);
}

Placement placementOf(int fighter, double time)
{
    if (isIn(grouping, time))
        return groupPlacementAt(fighter, time);

    if (fighter == vesper && time >= vesperLifted && time < landed)
        return time < letGo ? heldPlacement(time)
                            : hurledPlacement(westHurl(), time);

    if (fighter == warden && time >= heaved && time < wardenLanded)
        return time < overHip ? hippedPlacement(time)
                              : hurledPlacement(eastHurl(), time);

    auto footing = pathOf(fighter, time);
    return {.position = footing.position, .heading = footing.heading};
}

// --- Steps -----------------------------------------------------------------

using Steps = Vector<FootStep>;

void join(Steps& steps, const Steps& more)
{
    for (const auto& step: more)
        steps.add(step);
}

Steps exchangeSteps(int fighter, Side side)
{
    constexpr auto period = 0.62;
    constexpr auto swing = 0.27;

    auto late = fighter == vesper ? 0.0 : 0.14;
    auto after = late + (side == Left ? 0.0 : period * 0.5);
    auto steps = evenSteps(0.45 + after, 3.45 + late, period, swing);

    if (side == Left)
        join(steps,
             {{.start = 3.62, .end = 3.82, .ahead = 0.14},
              {.start = 4.22, .end = 4.36, .height = 0.03f},
              {.start = 5.34, .end = 5.52, .height = 0.04f},
              {.start = 6.08, .end = 6.22, .height = 0.03f},
              {.start = 6.5, .end = 6.68, .height = 0.04f},
              {.start = 7.12, .end = 7.32, .height = 0.05f}});
    else
        join(steps,
             {{.start = 3.8, .end = 3.96, .height = 0.04f, .ahead = 0.1},
              {.start = 4.66, .end = 4.84, .height = 0.04f},
              {.start = 5.22, .end = 5.33, .height = 0.03f},
              {.start = 5.86, .end = 6.02, .height = 0.03f},
              {.start = 6.26, .end = 6.38, .height = 0.03f},
              {.start = 6.98, .end = 7.2, .height = 0.05f}});

    if (fighter == vesper)
        join(steps,
             side == Left ? Steps {{.start = 8.2, .end = 8.46, .ahead = 0.2}}
                          : Steps {{.start = 8.48, .end = 8.7}});
    else
        join(steps,
             side == Left ? Steps {{.start = 8.24, .end = 8.44, .ahead = 0.1}}
                          : Steps {{.start = 8.0, .end = 8.2, .ahead = 0.25},
                                   {.start = 8.5, .end = 8.7}});

    join(steps, evenSteps(8.86 + after, 11.75, period, swing));
    return steps;
}

Steps throwSteps(int fighter, Side side)
{
    auto isLeft = side == Left;

    if (fighter == vesper)
    {
        auto steps = isLeft ? evenSteps(24.3, 25.1, 0.5, 0.24)
                            : evenSteps(24.55, 25.2, 0.5, 0.24);
        steps.add(
            {.start = letGo + 0.1, .end = landed, .height = 0.f, .ahead = 0.0});
        join(steps, evenSteps(isLeft ? 31.35 : 31.05, 35.3, 0.6, 0.32));
        return steps;
    }

    auto steps = isLeft ? evenSteps(24.35, 25.6, 0.56, 0.24)
                        : evenSteps(24.62, 25.7, 0.56, 0.24);
    join(steps, evenSteps(isLeft ? 26.34 : 26.2, 27.9, 0.28, 0.14));
    join(steps, evenSteps(isLeft ? 28.3 : 28.05, 28.95, 0.5, 0.22));
    join(steps, evenSteps(isLeft ? 29.4 : 29.8, 34.9, 0.86, 0.3));
    return steps;
}

FootStep shuffle(double start, double end, float height = 0.04f)
{
    return {.start = start, .end = end, .height = height};
}

// One that a move carries through the air: only where it lands is a step.
FootStep carried(double start, double end)
{
    return {.start = start, .end = end, .height = 0.f, .ahead = 0.0};
}

Steps pressingSteps(int fighter, Side side)
{
    constexpr auto period = 0.56;
    constexpr auto swing = 0.25;

    auto isLeft = side == Left;
    auto late = (fighter == vesper ? 0.0 : 0.12) + (isLeft ? 0.0 : period * 0.5);
    auto steps = evenSteps(12.2 + late, 13.3, period, swing);

    if (fighter == vesper)
        join(steps,
             isLeft ? Steps {shuffle(13.36, 13.52),
                             shuffle(13.76, 13.92),
                             shuffle(14.1, 14.24),
                             shuffle(14.6, 14.74),
                             shuffle(15.04, 15.18),
                             carried(15.46, 15.82),
                             shuffle(16.68, 16.82),
                             shuffle(18.0, 18.16),
                             shuffle(18.84, 18.98),
                             shuffle(19.32, 19.48),
                             shuffle(20.52, 20.7, 0.06f)}
                    : Steps {shuffle(13.56, 13.72),
                             shuffle(14.42, 14.56),
                             shuffle(15.2, 15.34),
                             carried(15.46, 15.82),
                             carried(16.1, 16.62),
                             shuffle(16.86, 17.0),
                             carried(17.45, 17.96),
                             shuffle(18.2, 18.33),
                             shuffle(19.04, 19.18),
                             carried(20.08, 20.5),
                             shuffle(20.74, 20.92, 0.06f)});
    else
        join(steps,
             isLeft ? Steps {shuffle(13.4, 13.56),
                             shuffle(13.8, 13.94),
                             shuffle(14.94, 15.08),
                             shuffle(16.4, 16.54),
                             shuffle(16.74, 16.88),
                             carried(17.52, 17.9),
                             shuffle(18.3, 18.44),
                             shuffle(18.96, 19.1),
                             shuffle(19.6, 19.76),
                             shuffle(20.26, 20.42, 0.06f),
                             shuffle(20.68, 20.84)}
                    : Steps {shuffle(13.66, 13.8),
                             carried(14.3, 14.7),
                             shuffle(15.1, 15.22),
                             carried(15.62, 16.02),
                             shuffle(16.56, 16.7),
                             shuffle(17.1, 17.24),
                             shuffle(17.96, 18.1),
                             shuffle(18.5, 18.62),
                             shuffle(19.24, 19.4),
                             shuffle(20.06, 20.22, 0.06f),
                             shuffle(20.46, 20.62)});

    join(steps, evenSteps(21.1 + late, 23.75, period, swing));
    return steps;
}

Steps runUpSteps(Side side)
{
    auto running = [](double start, double end)
    {
        return FootStep {.start = start, .end = end, .height = 0.24f, .ahead = 0.07};
    };
    auto climbing = [](double start, double end)
    { return FootStep {.start = start, .end = end, .height = 0.2f, .ahead = 0.0}; };

    auto steps = side == Left ? Steps {running(36.4, 36.58),
                                       running(36.8, 37.0),
                                       running(37.2, 37.4),
                                       running(37.58, 37.78),
                                       climbing(37.9, onLowCrates),
                                       carried(38.4, leapLands),
                                       shuffle(39.58, 39.74, 0.06f),
                                       shuffle(39.8, 39.9, 0.03f),
                                       shuffle(40.9, 41.1)}
                              : Steps {running(36.6, 36.78),
                                       running(37.0, 37.2),
                                       running(37.4, 37.58),
                                       running(37.76, 37.94),
                                       climbing(38.16, onHighCrates),
                                       carried(leaps, leapLands),
                                       shuffle(39.4, 39.58, 0.06f),
                                       shuffle(39.74, 39.8, 0.02f),
                                       shuffle(41.14, 41.32)};
    join(steps, evenSteps(side == Left ? 41.6 : 41.9, 45.3, 0.6, 0.27));
    return steps;
}

Steps chasingSteps(Side side)
{
    auto isLeft = side == Left;
    auto steps = evenSteps(isLeft ? 36.6 : 36.84, isLeft ? 38.8 : 39.0, 0.48, 0.23);
    steps.add(isLeft ? shuffle(39.0, 39.14) : shuffle(39.3, 39.44));
    steps.add(carried(heaved + 0.1, wardenLanded));
    join(steps, evenSteps(isLeft ? 43.34 : 43.6, 45.7, 0.52, 0.25));
    return steps;
}

Steps counteringSteps(int fighter, Side side)
{
    return fighter == vesper ? runUpSteps(side) : chasingSteps(side);
}

const Steps& stepsOf(int fighter, Side side, double time)
{
    static const auto inPress = std::array {
        std::array {pressingSteps(vesper, Left), pressingSteps(vesper, Right)},
        std::array {pressingSteps(warden, Left), pressingSteps(warden, Right)}};
    static const auto inCounter = std::array {
        std::array {counteringSteps(vesper, Left), counteringSteps(vesper, Right)},
        std::array {counteringSteps(warden, Left), counteringSteps(warden, Right)}};
    static const auto inExchange = std::array {
        std::array {exchangeSteps(vesper, Left), exchangeSteps(vesper, Right)},
        std::array {exchangeSteps(warden, Left), exchangeSteps(warden, Right)}};
    static const auto inThrow = std::array {
        std::array {throwSteps(vesper, Left), throwSteps(vesper, Right)},
        std::array {throwSteps(warden, Left), throwSteps(warden, Right)}};
    static const auto none = Steps {};

    if (isIn(grouping, time))
        return groupSteps(fighter, side);

    if (fighter > warden)
        return none;

    if (isIn(exchange, time))
        return inExchange[fighter][side];

    if (isIn(pressing, time))
        return inPress[fighter][side];

    if (isIn(countering, time))
        return inCounter[fighter][side];

    return isIn(throwing, time) ? inThrow[fighter][side] : none;
}

const Passage& passageAt(double time)
{
    static constexpr auto passages =
        std::array {exchange, pressing, throwing, countering, grouping};

    for (const auto& passage: passages)
    {
        if (isIn(passage, time))
            return passage;
    }

    return passages.back();
}

// 1 with the feet under the hips, to run or walk; 0 with them apart, on guard.
float strideAt(int fighter, double time)
{
    static const auto vesperStride = MotionTrack<float> {}
                                         .add(36.3, 0.f)
                                         .add(36.6, 1.f)
                                         .add(leaps, 1.f)
                                         .add(leapLands, 0.f)
                                         .add(39.35, 0.f)
                                         .add(39.6, 0.75f)
                                         .add(41.0, 0.75f)
                                         .add(43.4, 0.6f)
                                         .add(44.3, 0.f);
    static const auto wardenStride = MotionTrack<float> {}
                                         .add(36.5, 0.f)
                                         .add(36.9, 1.f)
                                         .add(38.3, 1.f)
                                         .add(38.9, 0.f)
                                         .add(43.4, 0.f)
                                         .add(43.8, 0.9f)
                                         .add(44.7, 0.9f)
                                         .add(45.3, 0.f);

    if (isIn(grouping, time))
        return groupStrideAt(fighter, time);

    return fighter == vesper ? vesperStride.at(time) : wardenStride.at(time);
}

// No step lands quite where the last one did; the passages meet without it.
Vec3 unevennessAt(int fighter, Side side, double time)
{
    constexpr auto amount = 0.045f;
    constexpr auto settled = 1.3;

    if (!isIn(exchange, time) && !isIn(pressing, time))
        return {};

    const auto& passage = passageAt(time);
    auto window =
        smoothly(passage.from, passage.from + settled, time)
        * (1.f - smoothly(passage.to - 2.0 * settled, passage.to - settled, time));
    auto phase =
        1.9f * static_cast<float>(fighter) + 0.8f * static_cast<float>(side);
    return Vec3 {loopWave(time, 83, phase), 0.f, loopWave(time, 97, 2.f * phase)}
           * (amount * window);
}

FootPlant plantOf(int fighter, Side side, double time)
{
    auto home = footHome(side);
    auto together = fromHomeToStride(side);

    auto footPath = [=](double at)
    {
        auto footing = pathOf(fighter, at);
        footing.position = footing.toWorld(together * strideAt(fighter, at)
                                           + unevennessAt(fighter, side, at));
        return footing;
    };

    return plantFootAt(
        footPath, home, stepsOf(fighter, side, time), passageAt(time).from, time);
}

const StanceTrack* stancesOf(int fighter, double time)
{
    static const auto inExchange = std::array {vesperExchange(), wardenExchange()};
    static const auto inThrow = std::array {vesperThrown(), wardenThrowing()};
    static const auto inPress = std::array {vesperPressing(), wardenPressing()};
    static const auto inCounter =
        std::array {vesperCountering(), wardenCountering()};

    if (isIn(grouping, time))
        return &groupStances(fighter);

    if (isIn(exchange, time))
        return &inExchange[fighter];

    if (isIn(pressing, time))
        return &inPress[fighter];

    if (isIn(countering, time))
        return &inCounter[fighter];

    return isIn(throwing, time) ? &inThrow[fighter] : nullptr;
}

// Breathing: whole breaths of the action's time per loop, so slow with it.
Stance breathing(Stance stance, double seconds, float phase)
{
    constexpr auto breathsPerLoop = 22;
    const auto& curve = actionCurve();
    auto share = curve.actionTimeAt(loopTime(seconds)) / curve.actionLength();
    auto breath = loopWave(share * loopSeconds, breathsPerLoop, phase);

    stance.hips.y += 0.006f * breath;
    stance.chestLean -= 0.012f * breath;
    stance.leftHand.y += 0.009f * breath;
    stance.rightHand.y += 0.007f * breath;
    return stance;
}

// Out of breath after the throw, and slow to get it back.
Stance panting(Stance stance, int fighter, double time)
{
    constexpr auto breathsPerLoop = 58;
    static const auto effort = MotionTrack<float> {}
                                   .add(41.4, 0.f)
                                   .add(43.0, 1.f)
                                   .add(46.0, 0.75f)
                                   .add(53.0, 0.f)
                                   .add(80.5, 0.f)
                                   .add(83.0, 1.f)
                                   .add(86.5, 0.8f)
                                   .add(89.6, 0.f);

    if (fighter > warden)
        return stance;

    auto amount = effort.at(time) * (fighter == vesper ? 1.f : 0.6f);
    auto breath = amount * loopWave(time, breathsPerLoop, 0.4f);
    stance.hips.y += 0.012f * breath;
    stance.chestLean -= 0.045f * breath;
    stance.headNod += 0.025f * breath;
    stance.leftHand.y += 0.02f * breath;
    stance.rightHand.y += 0.018f * breath;
    return stance;
}

// Weight going from foot to foot, the hips rising and sinking over it, and
// hands that never hold still. Whole waves of the action's time, as breathing.
Stance loosened(Stance stance, int fighter, double seconds, float amount)
{
    const auto& curve = actionCurve();
    auto share = curve.actionTimeAt(loopTime(seconds)) / curve.actionLength();
    auto phase = 2.3f * static_cast<float>(fighter);
    auto wave = [&](int turns, float at)
    { return amount * loopWave(share * loopSeconds, turns, at + phase); };

    auto sway = 0.65f * wave(47, 0.f) + 0.35f * wave(71, 1.1f);
    auto sink = 0.6f * wave(61, 0.7f) + 0.4f * wave(94, 2.6f);
    auto turn = 0.7f * wave(43, 1.9f) + 0.3f * wave(79, 0.4f);

    stance.hips = stance.hips + Vec3 {0.03f * sway, 0.024f * sink, 0.018f * turn};
    stance.hipTurn += 0.07f * turn;
    stance.chestTurn += 0.13f * turn - 0.03f * sway;
    stance.chestSide -= 0.05f * sway;
    stance.chestLean -= 0.03f * sink;
    stance.leftHand = stance.leftHand
                      + Vec3 {0.026f * wave(67, 0.2f),
                              0.034f * wave(59, 1.3f),
                              0.04f * wave(53, 2.9f)};
    stance.rightHand = stance.rightHand
                       + Vec3 {0.022f * wave(73, 1.7f),
                               0.03f * wave(57, 0.5f),
                               0.032f * wave(64, 3.6f)};
    stance.leftRoll += 0.16f * wave(51, 0.9f);
    stance.rightRoll += 0.14f * wave(62, 2.2f);
    stance.fists -= 0.12f + 0.1f * wave(49, 3.3f);
    return stance;
}

void standOnFeet(Stance& stance,
                 int fighter,
                 const Placement& placement,
                 double time)
{
    constexpr auto weightShift = 0.035f;
    constexpr auto dip = 0.018f;
    constexpr auto roll = 0.35f;
    constexpr auto ankleToBall = 0.12f;

    auto body =
        Footing {.position = placement.position, .heading = placement.heading};
    auto airborne = airborneAt(fighter, time);

    for (auto side: {Left, Right})
    {
        auto isLeft = side == Left;
        auto plant = plantOf(fighter, side, time);
        auto& foot = isLeft ? stance.leftFoot : stance.rightFoot;
        auto home = isLeft ? leftHome : rightHome;
        auto aside = Vec3 {isLeft ? ankleAside : -ankleAside, 0.f, 0.f};
        auto place = body.toLocal(plant.footing.position) - aside;
        auto turned = std::remainder(plant.footing.heading - body.heading, 2.f * pi);

        // A move turns a standing foot on its ball rather than on its ankle.
        auto guardTurn =
            isLeft ? guardStance().leftFoot.turn : guardStance().rightFoot.turn;
        auto sign = isLeft ? 1.f : -1.f;
        auto stepped = turned * (1.f - airborne);
        auto ballAt = [&](float turn)
        {
            auto angle = sign * turn + stepped;
            return Vec3 {std::sin(angle), 0.f, std::cos(angle)} * ankleToBall;
        };

        foot.place = foot.place + lerp(place, home, airborne) + ballAt(guardTurn)
                     - ballAt(foot.turn);
        foot.turn += sign * stepped;

        auto swing = plant.swing * (1.f - airborne);
        foot.lift += roll * swing;
        stance.hips.x += (isLeft ? -weightShift : weightShift) * swing;
        stance.hips.y -= dip * swing;
    }
}

Vec3 hipsOf(int fighter, double time)
{
    constexpr auto hipHeight = 0.9f;
    return placementOf(fighter, loopTime(time)).position
           + Vec3 {0.f, hipHeight, 0.f};
}

// What trails is led by the hips and by how they turn.
Vec3 trailOf(int fighter, double time)
{
    // Cloth swings in the action's time, which the slow stretch holds back.
    auto rate = static_cast<double>(actionCurve().rateAt(loopTime(time)));
    auto hipsBefore = [=](double at)
    { return hipsOf(fighter, time + (at - time) / rate); };
    return clothTrail(hipsBefore, time);
}

FightMoment::Character fighterAt(int fighter, double seconds)
{
    auto time = loopTime(seconds);
    auto placement = placementOf(fighter, time);
    const auto* stances = stancesOf(fighter, time);
    auto stance = stances != nullptr ? overlapped(*stances, time) : onGuard();
    stance = breathing(stance, seconds, 1.7f * static_cast<float>(fighter));
    stance = panting(stance, fighter, time);
    stance = loosened(stance, fighter, seconds, 1.f - airborneAt(fighter, time));
    standOnFeet(stance, fighter, placement, time);
    placement.trail = trailOf(fighter, time);
    return {.placement = placement, .stance = stance};
}

Vector<Contact> listDuelContacts()
{
    using enum Contact::Kind;
    using enum Contact::Part;

    return {{.name = "Vesper's lead punch, turned aside",
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::Face,
             .beside = {0.1f, 0.f, 0.06f},
             .time = 4.0},
            {.name = "the Warden's outside guard",
             .kind = Guard,
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::LeftForearm,
             .time = 4.0},
            {.name = "Vesper's low straight, stopped",
             .striker = vesper,
             .part = RightHand,
             .struck = warden,
             .spot = Spot::Belly,
             .beside = {0.04f, 0.f, 0.1f},
             .time = 4.42},
            {.name = "the Warden's low guard",
             .kind = Guard,
             .striker = warden,
             .part = LeftHand,
             .struck = vesper,
             .spot = Spot::RightForearm,
             .time = 4.42},
            {.name = "Vesper's punch to the body",
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::Belly,
             .time = 5.2,
             .hold = 0.05},
            {.name = "the Warden's straight, turned aside",
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::Face,
             .beside = {0.08f, 0.f, 0.08f},
             .time = 5.66},
            {.name = "Vesper's lead guard",
             .kind = Guard,
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::RightForearm,
             .time = 5.66},
            {.name = "the Warden's low punch, stopped",
             .striker = warden,
             .part = LeftHand,
             .struck = vesper,
             .spot = Spot::Belly,
             .beside = {0.06f, 0.f, 0.05f},
             .time = 6.05},
            {.name = "Vesper's low guard",
             .kind = Guard,
             .striker = vesper,
             .part = RightHand,
             .struck = warden,
             .spot = Spot::LeftForearm,
             .time = 6.05},
            {.name = "Vesper's high straight, stopped",
             .striker = vesper,
             .part = RightHand,
             .struck = warden,
             .spot = Spot::Face,
             .beside = {0.08f, -0.03f, 0.1f},
             .time = 6.45},
            {.name = "the Warden's high guard",
             .kind = Guard,
             .striker = warden,
             .part = LeftHand,
             .struck = vesper,
             .spot = Spot::RightForearm,
             .time = 6.45},
            {.name = "the Warden's straight to the chest",
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::Chest,
             .time = 6.92,
             .hold = 0.05},
            {.name = "Vesper's kick to the body",
             .striker = vesper,
             .part = LeftFoot,
             .struck = warden,
             .spot = Spot::Belly,
             .time = 7.92,
             .hold = 0.07},
            {.name = "the Warden's straight on the way in, turned aside",
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::Face,
             .beside = {0.12f, 0.f, -0.06f},
             .time = 13.62},
            {.name = "Vesper's guard on the way in",
             .kind = Guard,
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::RightForearm,
             .time = 13.62},
            {.name = "Vesper's rear elbow, on the forearm",
             .striker = vesper,
             .part = RightElbow,
             .struck = warden,
             .spot = Spot::LeftForearm,
             .time = 13.98,
             .hold = 0.05},
            {.name = "the Warden's knee, on crossed arms",
             .striker = warden,
             .part = RightKnee,
             .struck = vesper,
             .spot = Spot::LeftForearm,
             .time = 14.36,
             .hold = 0.05},
            {.name = "Vesper's lead elbow to the chest",
             .striker = vesper,
             .part = LeftElbow,
             .struck = warden,
             .spot = Spot::Chest,
             .time = 14.8,
             .hold = 0.06},
            {.name = "Vesper's knee, on crossed arms",
             .striker = vesper,
             .part = RightKnee,
             .struck = warden,
             .spot = Spot::LeftForearm,
             .time = 16.3,
             .hold = 0.06},
            {.name = "Vesper's sweep to the lead ankle",
             .striker = vesper,
             .part = RightFoot,
             .struck = warden,
             .spot = Spot::LeftAnkle,
             .time = 17.5,
             .hold = 0.06,
             .comes = 0.12},
            {.name = "Vesper's lead punch after the sweep, turned aside",
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::Face,
             .beside = {0.1f, 0.f, 0.1f},
             .time = 18.38},
            {.name = "the Warden's guard after the sweep",
             .kind = Guard,
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::LeftForearm,
             .time = 18.38},
            {.name = "the Warden's answer, turned aside",
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::Face,
             .beside = {0.12f, 0.f, -0.02f},
             .time = 18.74},
            {.name = "Vesper's guard against the answer",
             .kind = Guard,
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::RightForearm,
             .time = 18.74},
            {.name = "Vesper's kick, on crossed arms",
             .striker = vesper,
             .part = RightFoot,
             .struck = warden,
             .spot = Spot::LeftForearm,
             .time = clashSeconds,
             .hold = 0.1},
            {.name = "the Warden's grab at the wrist",
             .kind = Hold,
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::RightForearm,
             .time = grabbed,
             .hold = 0.3,
             .comes = 0.2},
            {.name = "Vesper's hold on the arm",
             .kind = Hold,
             .striker = vesper,
             .part = LeftHand,
             .struck = warden,
             .spot = Spot::RightForearm,
             .time = 39.76,
             .hold = overHip - 0.08 - 39.76,
             .comes = 0.24,
             .leaves = 0.14},
            {.name = "the Warden's left hand on the ankle",
             .kind = Hold,
             .striker = warden,
             .part = LeftHand,
             .struck = vesper,
             .spot = Spot::RightAnkle,
             .time = 25.76,
             .hold = letGo - 25.76,
             .leaves = 0.16},
            {.name = "the Warden's right hand on the ankle",
             .kind = Hold,
             .striker = warden,
             .part = RightHand,
             .struck = vesper,
             .spot = Spot::RightAnkle,
             .time = 25.8,
             .hold = letGo - 25.8,
             .leaves = 0.16}};
}

Vector<Contact> listContacts()
{
    auto contacts = listDuelContacts();

    for (const auto& contact: groupContacts())
        contacts.add(contact);

    return contacts;
}
} // namespace

float Contact::amountAt(double seconds) const
{
    auto since = loopTime(seconds) - time;

    if (since <= 0.0)
    {
        auto into = static_cast<float>(std::max(1.0 + since / comes, 0.0));
        return into * into;
    }

    return 1.f - smoothly(hold, hold + leaves, since);
}

const Vector<Contact>& allContacts()
{
    static const auto contacts = listContacts();
    return contacts;
}

Vector<Contact> contactsAt(double seconds)
{
    auto happening = Vector<Contact> {};

    for (auto wantsGuards: {false, true})
    {
        for (const auto& contact: allContacts())
        {
            auto isGuard = contact.kind != Contact::Kind::Blow;

            if (isGuard == wantsGuards && contact.amountAt(seconds) > 0.f)
                happening.add(contact);
        }
    }

    return happening;
}

Vec3 clothTrail(const std::function<Vec3(double)>& hips, double time)
{
    constexpr auto clothReach = 1.1f;
    constexpr auto farthest = 0.9f;

    auto trail = trailBehind(hips, time) * clothReach;
    auto away = length(trail);
    return away > farthest ? trail * (farthest / away) : trail;
}

FightMoment fightAt(double seconds)
{
    static constexpr auto scales =
        std::array {1.f, 1.f, 0.965f, 1.03f, 0.985f, 1.015f, 0.95f};

    auto isWaiting = !isIn(grouping, loopTime(seconds));
    auto moment = FightMoment {};

    for (int fighter = 0; fighter < fighterCount; ++fighter)
    {
        auto& character = moment.characters[fighter];

        if (fighter > warden
            && (isWaiting || isBackInDoorway(fighter, loopTime(seconds))))
        {
            auto doorway = doorwayOf(fighter);
            auto phase = 1.5f * static_cast<float>(fighter);
            character = {.placement = {.position = doorway.position,
                                       .heading = doorway.heading},
                         .stance = breathing(standingStance(), seconds, phase)};
        }
        else
        {
            character = fighterAt(fighter, seconds);
        }

        character.placement.scale = scales[fighter];
    }

    return moment;
}

bool isFootPlanted(int fighter, Side side, double seconds)
{
    auto time = loopTime(seconds);

    struct Raised
    {
        int fighter = vesper;
        Side side = Left;
        double from = 0.0;
        double to = 0.0;
    };

    static constexpr auto raised = std::array {Raised {vesper, Left, 7.5, 8.5},
                                               Raised {warden, Right, 13.8, 14.72},
                                               Raised {vesper, Left, 15.4, 15.88},
                                               Raised {vesper, Right, 15.4, 15.88},
                                               Raised {warden, Right, 15.18, 16.12},
                                               Raised {vesper, Right, 15.86, 16.7},
                                               Raised {vesper, Right, 16.95, 18.08},
                                               Raised {warden, Left, 17.36, 18.12},
                                               Raised {vesper, Right, 19.45, 20.68},
                                               Raised {vesper, Right, 25.2, letGo},
                                               Raised {vesper, Right, 72.7, 74.1},
                                               Raised {vesper, Right, 80.2, 81.4}};

    for (const auto& move: raised)
    {
        if (fighter == move.fighter && side == move.side && time > move.from
            && time < move.to)
            return false;
    }

    auto isOffTheGround = [=](const Flight& flight)
    {
        return fighter == flight.fighter && time > flight.from - 0.05
               && time < flight.to;
    };
    auto inGroup = groupFlights(fighter);

    if (std::any_of(flights.begin(), flights.end(), isOffTheGround)
        || std::any_of(inGroup.begin(), inGroup.end(), isOffTheGround))
        return false;

    return plantOf(fighter, side, time).swing <= 0.f;
}

Vec3 circuitCentreAt(double seconds)
{
    constexpr auto crossedArms = Vec3 {0.f, 0.34f, 0.f};
    constexpr auto closesFrom = Vec3 {0.f, 1.2f, 0.f};
    constexpr auto allCircuit = 27.0;

    static const auto clash = betweenBodiesAt(clashSeconds) + crossedArms;
    constexpr auto atVespersFeet = Vec3 {0.f, 0.05f, 0.5f};
    constexpr auto whereSheStops = Vec3 {-0.7f, 1.f, -1.5f};
    constexpr auto allCircuitAgain = 60.0;

    auto time = loopTime(seconds);

    if (time < groupFrom)
        return time < allCircuit ? clash : closesFrom;

    if (time >= falls.front().hit)
        return finaleWipeCentreAt(time);

    return time < allCircuitAgain ? atVespersFeet : whereSheStops;
}

Vec3 bodyAt(int fighter, double seconds)
{
    constexpr auto samples = 7;
    constexpr auto reach = 0.22;

    auto sum = Vec3 {};

    for (int i = 0; i < samples; ++i)
    {
        auto offset = reach * (2.0 * i / (samples - 1) - 1.0);
        sum = sum + hipsOf(fighter, seconds + offset);
    }

    return sum * (1.f / samples);
}

Vec3 betweenBodiesAt(double seconds)
{
    return (bodyAt(vesper, seconds) + bodyAt(warden, seconds)) * 0.5f;
}

ChunkShift
    chunkShiftAt(const WallImpact& impact, float along, float up, double seconds)
{
    constexpr auto reach = 1.15f;
    constexpr auto crackSpeed = 9.f;
    constexpr auto farthestOut = 0.15f;
    constexpr auto seatingFrom = 57.0;
    constexpr auto seatingTo = 63.0;

    auto away = std::hypot(along, up);
    auto time = loopTime(seconds) - impact.seconds;

    if (away >= reach || time <= 0.0 || loopTime(seconds) >= seatingTo)
        return {};

    auto isBehindThem = std::abs(along) < 0.3f && up < 0.5f;
    auto delay =
        isBehindThem ? impact.freed : static_cast<double>(away / crackSpeed);
    auto burst =
        static_cast<float>(1.0 - std::exp(-std::max(time - delay, 0.0) / 0.05));
    auto seated = smoothly(seatingFrom, seatingTo, loopTime(seconds));
    auto near = 1.f - away * away / (reach * reach);
    auto amount = burst * (1.f - seated) * near;

    auto shift = ChunkShift {.outward = farthestOut * (isBehindThem ? 0.4f : 1.f),
                             .tilt = -0.35f * up,
                             .turn = 0.35f * along};
    auto toward = impact.outward * amount;
    return {.outward = shift.outward * toward,
            .tilt = shift.tilt * toward,
            .turn = shift.turn * toward};
}
} // namespace OverclockDemo
