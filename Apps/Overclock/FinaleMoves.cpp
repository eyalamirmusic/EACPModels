#include "FinaleMoves.h"

#include <numbers>

namespace OverclockDemo
{
namespace
{
constexpr auto straightAngle = std::numbers::pi_v<float>;
constexpr auto lyingDepth = -0.85f;
constexpr auto onTheBack = -1.48f;

// --- Stances ---------------------------------------------------------------

Stance wardingOff()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.04f, -0.2f, 0.1f};
            s.hipTurn = -0.15f;
            s.chestTurn = -0.1f;
            s.chestLean = 0.12f;
            s.leftHand = {0.1f, 1.62f, 0.46f};
            s.leftElbow = {0.8f, -0.5f, 0.2f};
            s.rightHand = {-0.2f, 1.12f, 0.24f};
            s.fists = 0.4f;
        });
}

Stance steeringPast()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.05f, -0.24f, 0.02f};
            s.hipTurn = 0.35f;
            s.chestTurn = 0.6f;
            s.chestLean = 0.2f;
            s.leftHand = {0.12f, 1.14f, 0.5f};
            s.rightHand = {-0.02f, 1.06f, 0.42f};
            s.fists = 0.2f;
            s.rightFoot = {.turn = -0.3f, .lift = 0.4f};
        });
}

Stance palmDrawn()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.05f, -0.24f, -0.06f};
            s.hipTurn = -0.75f;
            s.chestTurn = -1.f;
            s.chestLean = 0.12f;
            s.leftHand = {0.12f, 1.24f, 0.46f};
            s.rightHand = {-0.32f, 1.08f, -0.06f};
            s.fists = 0.3f;
        });
}

Stance palmDriven()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.04f, -0.26f, 0.22f};
            s.hipTurn = 0.4f;
            s.chestTurn = 0.75f;
            s.chestLean = 0.22f;
            s.rightHand = {-0.06f, 1.26f, 0.78f};
            s.leftHand = {0.26f, 1.12f, 0.12f};
            s.fists = 0.f;
            s.rightFoot = {.turn = -0.45f, .lift = 0.6f};
        });
}

Stance spinningLow(const Stance::Foot& sweepingFoot, float turn)
{
    return changed(
        [&](Stance& s)
        {
            s.hips = {0.07f, -0.5f, 0.04f};
            s.hipTurn = turn;
            s.chestTurn = 1.1f * turn;
            s.chestLean = 0.52f;
            s.leftHand = {0.4f, 0.62f, 0.36f};
            s.rightHand = {-0.42f, 0.82f, 0.08f};
            s.fists = 0.3f;
            s.leftFoot.lift = 0.5f;
            s.rightFoot = sweepingFoot;
        });
}

Stance legDrawnIn()
{
    return spinningLow({.place = {-0.24f, 0.02f, -0.04f}, .turn = -0.1f}, -0.7f);
}

Stance legSweptAcross()
{
    return spinningLow(
        {.place = {0.16f, 0.03f, 0.92f}, .turn = -0.9f, .lift = -0.2f}, 0.4f);
}

Stance legSweptPast()
{
    return spinningLow({.place = {0.46f, 0.02f, 0.56f}, .turn = -0.9f}, 0.8f);
}

// An arm has come over the right shoulder; both hands go up to it.
Stance takingTheArm()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.24f, -0.02f};
            s.hipTurn = 0.f;
            s.chestTurn = -0.15f;
            s.chestLean = 0.14f;
            s.headTurn = -0.3f;
            s.leftHand = {-0.08f, 1.38f, 0.32f};
            s.rightHand = {-0.24f, 1.44f, 0.24f};
            s.fists = 0.6f;
            s.rightFoot.turn = 0.2f;
        });
}

Stance underTheWeight()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.42f, -0.12f};
            s.hipTurn = 0.f;
            s.hipLean = 0.3f;
            s.chestTurn = 0.05f;
            s.chestLean = 0.5f;
            s.leftHand = {-0.06f, 1.08f, 0.46f};
            s.rightHand = {-0.2f, 1.16f, 0.4f};
            s.fists = 0.9f;
            s.leftFoot.turn = 0.15f;
            s.rightFoot = {.turn = 0.25f, .lift = 0.1f};
        });
}

Stance pullingOver()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.24f, -0.2f};
            s.hipTurn = 0.2f;
            s.hipLean = 0.55f;
            s.chestTurn = 0.4f;
            s.chestLean = 0.95f;
            s.headNod = 0.1f;
            s.leftHand = {0.06f, 0.7f, 0.6f};
            s.rightHand = {-0.1f, 0.78f, 0.62f};
            s.fists = 0.8f;
            s.leftFoot.turn = 0.15f;
            s.rightFoot = {.turn = 0.25f, .lift = 0.3f};
        });
}

Stance runningFlatOut(float arms)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.13f, 0.06f};
            s.hipTurn = 0.22f * arms;
            s.chestTurn = -0.32f * arms;
            s.chestLean = 0.36f;
            s.leftHand = {0.22f, 1.05f + 0.13f * arms, 0.16f + 0.27f * arms};
            s.rightHand = {-0.22f, 1.05f - 0.13f * arms, 0.16f - 0.27f * arms};
            s.leftElbow = {0.3f, -0.7f, -1.f};
            s.rightElbow = {-0.3f, -0.7f, -1.f};
            s.fists = 0.6f;
            s.leftFoot = {.turn = 0.05f, .lift = 0.15f};
            s.rightFoot = {.turn = 0.05f, .lift = 0.15f};
        });
}

// Folded on the kerb's edge with the way back in sight.
Stance coiledOnTheKerb()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.4f, -0.04f};
            s.hipTurn = -0.4f;
            s.chestTurn = -0.3f;
            s.chestLean = 0.45f;
            s.leftHand = {0.32f, 0.96f, 0.3f};
            s.rightHand = {-0.34f, 0.84f, -0.1f};
            s.fists = 0.5f;
            s.leftFoot.lift = 0.3f;
            s.rightFoot.lift = 0.5f;
        });
}

Stance kickInTheAir(float reach)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.15f + 0.25f * reach;
            s.hipLean = -0.1f - 0.2f * reach;
            s.chestTurn = 0.f;
            s.chestLean = 0.2f - 0.1f * reach;
            s.leftHand = {0.34f, 1.26f, 0.3f};
            s.rightHand = {-0.42f, 1.02f, 0.02f};
            s.fists = 0.7f;
            s.leftFoot = {.place = {0.f, 0.46f, -0.3f}, .lift = 0.6f};
            s.rightFoot = {
                .place = {0.1f, 0.5f + 0.24f * reach, 0.5f + 0.5f * reach},
                .turn = -0.5f,
                .lift = 0.3f - 1.2f * reach};
        });
}

Stance landingWide()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.38f, 0.04f};
            s.hipTurn = -0.3f;
            s.chestTurn = -0.2f;
            s.chestLean = 0.42f;
            s.leftHand = {0.42f, 0.94f, 0.34f};
            s.rightHand = {-0.44f, 0.98f, 0.12f};
            s.fists = 0.4f;
            s.rightFoot.lift = 0.4f;
        });
}

Stance turningTheThrust()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.06f, -0.2f, -0.02f};
            s.hipTurn = -0.5f;
            s.chestTurn = -0.7f;
            s.chestLean = 0.1f;
            s.chestSide = 0.12f;
            s.leftHand = {0.02f, 1.2f, 0.5f};
            s.rightHand = {-0.28f, 1.1f, 0.14f};
            s.fists = 0.4f;
        });
}

Stance heelRaised()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.09f, -0.1f, 0.02f};
            s.hipTurn = 0.1f;
            s.chestTurn = -0.1f;
            s.chestLean = 0.1f;
            s.leftHand = {0.26f, 1.2f, 0.32f};
            s.rightHand = {-0.3f, 1.04f, 0.16f};
            s.rightFoot = {
                .place = {0.04f, 0.66f, 0.42f}, .turn = -0.6f, .lift = 0.1f};
        });
}

Stance heelDriven()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.09f, -0.08f, 0.14f};
            s.hipTurn = 0.35f;
            s.hipLean = -0.2f;
            s.chestTurn = 0.f;
            s.chestLean = -0.04f;
            s.leftHand = {0.3f, 1.2f, 0.26f};
            s.rightHand = {-0.36f, 0.96f, 0.06f};
            s.rightFoot = {
                .place = {0.1f, 0.88f, 1.02f}, .turn = -0.7f, .lift = -1.f};
        });
}

Stance catchingBreath()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.13f, 0.f};
            s.hipTurn = -0.2f;
            s.chestTurn = -0.15f;
            s.chestLean = 0.28f;
            s.headNod = -0.04f;
            s.leftHand = {0.26f, 0.98f, 0.32f};
            s.rightHand = {-0.26f, 0.92f, 0.24f};
            s.fists = 0.45f;
        });
}

Stance steppingBack(float arms)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.11f, -0.01f};
            s.hipTurn = -0.2f + 0.08f * arms;
            s.chestTurn = -0.2f - 0.1f * arms;
            s.chestLean = 0.16f;
            s.leftHand = {0.24f, 1.14f, 0.36f + 0.05f * arms};
            s.rightHand = {-0.22f, 1.06f, 0.28f - 0.05f * arms};
            s.fists = 0.7f;
        });
}

Stance batonOverhead()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {-0.02f, -0.12f, 0.06f};
            s.hipTurn = -0.5f;
            s.chestTurn = -0.7f;
            s.chestLean = -0.04f;
            s.leftHand = {0.16f, 1.34f, 0.46f};
            s.rightHand = {-0.32f, 1.86f, -0.02f};
            s.rightElbow = {-1.f, 0.f, 0.f};
            s.fists = 1.05f;
        });
}

Stance batonBroughtDown(float past)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.03f, -0.24f, 0.18f};
            s.hipTurn = 0.2f + 0.2f * past;
            s.chestTurn = 0.3f + 0.3f * past;
            s.chestLean = 0.24f + 0.3f * past;
            s.leftHand = {0.32f, 1.06f, 0.1f};
            s.rightHand = {-0.14f, 1.6f - 0.34f * past, 0.62f};
            s.rightElbow = {-0.9f, -0.4f, 0.f};
            s.fists = 1.05f;
            s.rightFoot = {.turn = -0.35f, .lift = 0.5f};
        });
}

Stance batonBarring(float given)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.f, -0.22f, -0.08f * given};
            s.hipTurn = -0.1f;
            s.chestTurn = 0.05f;
            s.chestLean = 0.16f - 0.2f * given;
            s.leftHand = {0.24f, 1.3f, 0.36f - 0.06f * given};
            s.rightHand = {-0.2f, 1.36f, 0.5f - 0.12f * given};
            s.fists = 1.05f;
        });
}

Stance batonLevelled(float reach)
{
    return changed(
        [=](Stance& s)
        {
            s.hips = {0.02f, -0.2f, -0.04f + 0.2f * reach};
            s.hipTurn = -0.6f + 0.9f * reach;
            s.chestTurn = -0.9f + 1.5f * reach;
            s.chestLean = 0.1f + 0.14f * reach;
            s.rightHand = {-0.42f + 0.34f * reach, 1.2f, -0.06f + 0.76f * reach};
            s.rightElbow = {-0.9f, -0.6f, -0.2f};
            s.leftHand = {0.14f, 1.18f, 0.42f - 0.3f * reach};
            s.fists = 1.05f;
            s.rightFoot = {.turn = -0.35f, .lift = 0.5f * reach};
        });
}

Stance reachingOver()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.12f, 0.1f};
            s.hipTurn = 0.2f;
            s.chestTurn = 0.4f;
            s.chestLean = 0.24f;
            s.leftHand = {0.34f, 1.1f, 0.3f};
            s.rightHand = {-0.14f, 1.44f, 0.72f};
            s.rightElbow = {-0.8f, -0.4f, 0.f};
            s.fists = 0.3f;
            s.rightFoot = {.turn = -0.3f, .lift = 0.4f};
        });
}

Stance reachingWide()
{
    auto stance = reachingOver();
    stance.chestTurn = 0.1f;
    stance.leftHand = {0.52f, 1.16f, 0.3f};
    stance.rightHand = {-0.5f, 1.46f, 0.4f};
    return stance;
}

// In the air with nothing to hold on to, one arm still ahead.
Stance carriedOver()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestTurn = 0.2f;
            s.chestLean = 0.4f;
            s.headNod = 0.35f;
            s.leftHand = {0.52f, 1.2f, 0.3f};
            s.rightHand = {-0.16f, 1.34f, 0.6f};
            s.fists = 0.3f;
            s.leftFoot = {.place = {0.06f, 0.16f, -0.5f}, .lift = 0.6f};
            s.rightFoot = {.place = {0.f, 0.3f, 0.02f}, .turn = -0.3f, .lift = 0.6f};
        });
}

Stance foldedByTheBlow()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestTurn = 0.1f;
            s.chestLean = 0.55f;
            s.headNod = 0.4f;
            s.leftHand = {0.34f, 1.1f, 0.5f};
            s.rightHand = {-0.34f, 1.04f, 0.52f};
            s.fists = 0.4f;
            s.leftFoot = {.place = {0.02f, 0.1f, 0.1f}, .lift = 0.3f};
            s.rightFoot = {.place = {0.f, 0.14f, 0.7f}, .lift = 0.2f};
        });
}

Stance pushedFromBehind()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {0.f, -0.06f, 0.16f};
            s.hipTurn = 0.f;
            s.chestTurn = 0.f;
            s.chestLean = -0.22f;
            s.headNod = -0.25f;
            s.leftHand = {0.44f, 1.24f, 0.2f};
            s.rightHand = {-0.44f, 1.2f, 0.18f};
            s.fists = 0.6f;
            s.leftFoot = {.place = {0.f, 0.04f, -0.1f}, .lift = 0.5f};
            s.rightFoot = {.place = {0.f, 0.06f, 0.f}, .lift = 0.7f};
        });
}

Stance sprawledAhead()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestLean = -0.06f;
            s.headTurn = 0.5f;
            s.leftHand = {0.48f, 1.6f, -0.08f};
            s.rightHand = {-0.46f, 1.36f, -0.06f};
            s.leftElbow = {1.f, 0.f, 0.f};
            s.rightElbow = {-1.f, 0.f, 0.f};
            s.fists = 0.3f;
            // Far enough down that the raised heels do not bend the knees.
            s.leftFoot = {.place = {0.06f, -0.22f, -0.61f}, .lift = 1.1f};
            s.rightFoot = {.place = {-0.08f, -0.22f, 0.18f}, .lift = 1.1f};
        });
}

Stance sprawledBack()
{
    return changed(
        [](Stance& s)
        {
            s.hips = {};
            s.hipTurn = 0.f;
            s.chestLean = 0.08f;
            s.headNod = 0.12f;
            s.headTurn = -0.3f;
            s.leftHand = {0.56f, 1.02f, 0.02f};
            s.rightHand = {-0.54f, 1.24f, 0.04f};
            s.leftElbow = {1.f, -0.2f, 0.f};
            s.rightElbow = {-1.f, 0.f, 0.f};
            s.fists = 0.25f;
            s.leftFoot = {.place = {0.08f, 0.04f, -0.28f}, .lift = 0.2f};
            s.rightFoot = {.place = {-0.06f, 0.3f, 0.56f}, .lift = 0.2f};
        });
}

// --- Vesper ----------------------------------------------------------------

void addVespersFinale(GroupPart& part)
{
    part.place.add(68.7, {-0.7f, 0.f, -1.5f})
        .add(69.8, {-0.58f, 0.f, -0.95f}, 0.2f)
        .add(70.35, {-0.62f, 0.f, -0.62f}, 0.6f)
        .add(70.9, {-0.36f, 0.f, -0.08f})
        .add(71.5, {-0.38f, 0.f, -0.08f})
        .add(73.1, {-0.24f, 0.f, 0.1f})
        .add(75.5, {-0.2f, 0.f, 0.08f})
        .add(76.1, {0.2f, 0.f, 0.08f}, 0.8f)
        .add(76.8, {2.4f, 0.f, -0.28f}, 1.f)
        .add(77.4, {4.55f, 0.f, -0.5f}, 0.8f)
        .add(77.7, {5.12f, 0.f, -0.5f})
        .add(77.9, {4.85f, 0.3f, -0.44f}, 1.f)
        .add(78.1, {4.38f, 0.36f, -0.34f}, 0.9f)
        .add(78.28, {4.14f, 0.22f, -0.36f}, 1.f)
        .add(78.45, {4.04f, 0.f, -0.4f})
        .add(78.8, {4.03f, 0.f, -0.44f})
        .add(79.75, {3.62f, 0.f, -1.62f}, 0.3f)
        .add(80.38, {3.4f, 0.f, -1.6f}, 0.2f)
        .add(80.68, {3.4f, 0.f, -2.16f})
        .add(81.4, {3.38f, 0.f, -2.16f})
        .add(84.0, {3.2f, 0.f, -1.9f}, 0.2f)
        .add(85.5, {1.6f, 0.f, 0.f}, 0.8f)
        .add(87.2, {0.f, 0.f, 1.f});
    part.heading.add(68.8, 12.5f)
        .add(69.75, 12.05f, 0.2f)
        .add(70.7, 14.0f)
        .add(71.6, 13.95f)
        .add(72.6, 13.05f)
        .add(73.35, 13.05f)
        .add(74.2, 12.66f)
        .add(75.6, 12.6f)
        .add(76.3, 14.2f, 0.1f)
        .add(77.2, 14.15f)
        .add(77.75, 11.7f, 0.5f)
        .add(78.05, 11.38f)
        .add(78.7, 11.35f)
        .add(79.7, 10.38f)
        .add(80.05, 10.3f, 0.3f)
        .add(80.6, 8.2f)
        .add(81.7, 8.2f)
        .add(83.4, 10.6f, 0.4f)
        .add(84.6, 10.75f, 0.2f)
        .add(87.0, 3.f * straightAngle);
    part.stride.add(68.0, 0.f)
        .add(75.8, 0.f)
        .add(76.2, 0.9f)
        .add(77.3, 0.9f)
        .add(77.7, 0.1f)
        .add(83.4, 0.f)
        .add(84.3, 0.7f)
        .add(85.8, 0.7f)
        .add(86.9, 0.f);
    part.flights.add({vesper, 77.72, 78.45, 0.12});
    part.stances.add(68.8, onGuard(), 0.2f)
        .add(69.45, steppingBack(0.6f), 0.4f)
        .add(69.85, wardingOff())
        .add(70.25, steeringPast(), 0.4f)
        .add(70.7, palmDrawn(), 0.3f)
        .strike(70.95, palmDriven(), 1.6f)
        .add(71.12, palmDriven(), 0.2f)
        .add(71.7, onGuard(), 0.3f)
        .add(72.68, steppingBack(-0.5f))
        .add(72.88, legDrawnIn(), 0.4f)
        .add(73.2, legSweptAcross(), 1.f)
        .add(73.46, legSweptPast(), 0.3f)
        .add(74.05, onGuard(), 0.3f)
        .add(74.55, takingTheArm(), 0.2f)
        .add(74.92, underTheWeight(), 0.4f)
        .add(75.42, pullingOver(), 0.4f)
        .add(75.7, pullingOver(), 0.2f)
        .add(76.1, runningFlatOut(-0.6f), 0.4f)
        .add(76.42, runningFlatOut(1.f), 0.2f)
        .add(76.74, runningFlatOut(-1.f), 0.2f)
        .add(77.06, runningFlatOut(1.f), 0.2f)
        .add(77.36, runningFlatOut(-0.6f), 0.4f)
        .add(77.68, coiledOnTheKerb(), 0.3f)
        .add(77.9, kickInTheAir(0.f), 0.6f)
        .strike(78.1, kickInTheAir(1.f), 1.6f)
        .add(78.18, kickInTheAir(0.9f), 0.2f)
        .add(78.31, kickInTheAir(0.f), 0.6f)
        .add(78.45, landingWide())
        .add(78.7, landingWide(), 0.2f)
        .add(79.3, onGuard(), 0.3f)
        .add(80.0, turningTheThrust(), 0.2f)
        .add(80.3, steeringPast(), 0.3f)
        .add(80.52, heelRaised(), 0.6f)
        .strike(80.72, heelDriven(), 1.6f)
        .add(80.84, heelDriven(), 0.2f)
        .add(81.06, heelRaised(), 0.6f)
        .add(81.5, landingWide(), 0.3f)
        .add(82.4, catchingBreath(), 0.3f)
        .add(83.5, catchingBreath(), 0.2f)
        .add(84.6, steppingBack(1.f), 0.3f)
        .add(85.6, steppingBack(-1.f), 0.3f)
        .add(86.7, catchingBreath(), 0.2f)
        .add(88.6, onGuard());
}

// --- The Wardens -----------------------------------------------------------

// Keeps out of it, and is the one who is left.
void addFirstWardensFinale(GroupPart& part)
{
    part.place.add(68.6, {1.25f, 0.f, -1.95f})
        .add(71.5, {1.0f, 0.f, -2.7f}, 0.3f)
        .add(74.5, {0.9f, 0.f, -2.9f}, 0.3f)
        .add(77.5, {0.1f, 0.f, -2.9f}, 0.4f)
        .add(80.6, {-0.5f, 0.f, -2.6f}, 0.3f)
        .add(83.4, {-0.5f, 0.f, -2.3f}, 0.4f)
        .add(86.8, {0.f, 0.f, -1.f});
    part.stances.add(70.2, steppingBack(1.f), 0.3f)
        .add(71.3, steppingBack(-0.5f), 0.3f)
        .add(73.4, onGuard(), 0.3f)
        .add(76.0, steppingBack(1.f), 0.3f)
        .add(78.4, onGuard(), 0.3f)
        .add(81.4, steppingBack(-1.f), 0.3f)
        .add(83.4, catchingBreath(), 0.3f)
        .add(85.0, steppingBack(0.8f), 0.3f)
        .add(86.6, catchingBreath(), 0.2f)
        .add(88.8, onGuard());
}

// Brings a baton down, and is led on into the other one's.
void addSecondWardensFinale(GroupPart& part)
{
    part.commits.add({70.75, loopSeconds});
    part.glances.add({69.95, 70.75, {1.f, 0.f, -0.04f}});
    part.place.add(68.7, {-1.95f, 0.f, 0.7f})
        .add(69.8, {-1.2f, 0.f, 0.f}, 0.4f)
        .add(70.15, {-0.6f, 0.f, 0.24f}, 1.f)
        .add(70.55, {0.34f, 0.f, 0.02f})
        .add(70.95, {0.36f, 0.f, 0.f})
        .add(71.22, {0.62f, -0.14f, 0.f}, 1.f)
        .add(71.45, {0.9f, lyingDepth + 0.02f, 0.f});
    part.pitch.add(70.97, 0.f).add(71.45, 1.58f, 0.2f).add(71.6, 1.55f);
    part.flights.add({2, 70.98, loopSeconds, 0.25});
    part.stances.add(69.0, batonOverhead(), 0.3f)
        .add(69.6, batonOverhead(), 0.2f)
        .strike(69.86, batonBroughtDown(0.f), 1.5f)
        .add(70.2, batonBroughtDown(1.f), 0.4f)
        .add(70.55, batonBroughtDown(0.5f), 0.1f)
        .add(70.93, batonBroughtDown(0.6f))
        .add(71.08, pushedFromBehind(), 0.4f)
        .add(71.45, sprawledAhead(), 0.1f);
    part.batonAlong.add(68.4, {0.35f, 1.f, 0.35f})
        .add(69.5, {0.2f, 1.f, -0.4f})
        .add(69.88, {0.f, 0.7f, 0.8f}, 0.6f)
        .add(70.5, {0.1f, 0.3f, 1.f})
        .add(70.95, {0.1f, 0.3f, 1.f})
        .add(71.4, {-0.7f, 0.7f, 0.2f});
}

// Bars the other baton, waits, thrusts, and goes through the crates.
void addThirdWardensFinale(GroupPart& part)
{
    constexpr auto throughCrates = Vec3 {4.92f, -0.66f, -2.65f};

    part.commits.add({80.6, loopSeconds});
    part.glances.add({69.3, 71.2, {-1.f, 0.f, 0.f}});
    part.glances.add({79.85, 80.6, {1.f, 0.f, -0.16f}});
    part.place.add(68.8, {1.75f, 0.f, 0.2f})
        .add(70.3, {1.62f, 0.f, 0.02f})
        .add(70.62, {1.72f, 0.f, 0.f}, 0.2f)
        .add(71.6, {2.5f, 0.f, -0.9f}, 0.5f)
        .add(74.0, {2.5f, 0.f, -2.3f}, 0.4f)
        .add(77.0, {2.3f, 0.f, -2.8f}, 0.3f)
        .add(79.2, {2.2f, 0.f, -2.7f}, 0.2f)
        .add(80.0, {2.78f, 0.f, -2.32f}, 0.7f)
        .add(80.4, {3.8f, 0.f, -2.74f}, 0.9f)
        .add(80.72, {4.24f, 0.f, -2.6f}, 0.4f)
        .add(80.9, {4.62f, -0.05f, -2.63f}, 1.f)
        .add(81.22, throughCrates)
        .add(81.6, throughCrates + Vec3 {0.04f, -0.08f, 0.f});
    part.pitch.add(80.74, 0.f)
        .add(81.0, 0.95f, 1.f)
        .add(81.2, 1.34f)
        .add(81.7, 1.4f);
    part.flights.add({3, 80.76, loopSeconds, 0.2});
    part.stances.add(69.4, batonBarring(0.f), 0.3f)
        .add(70.44, batonBarring(0.f), 0.1f)
        .strike(70.62, batonBarring(1.f), 1.3f)
        .add(71.4, batonBarring(0.3f), 0.3f)
        .add(73.0, batonLevelled(0.f), 0.3f)
        .add(75.4, batonBarring(0.f), 0.3f)
        .add(78.4, batonBarring(0.2f), 0.3f)
        .add(79.5, batonLevelled(0.f), 0.3f)
        .strike(80.0, batonLevelled(1.f), 1.5f)
        .add(80.4, batonLevelled(0.8f), 0.3f)
        .add(80.7, batonBroughtDown(0.6f))
        .add(80.86, pushedFromBehind(), 0.4f)
        .add(81.25, sprawledAhead(), 0.1f);
    part.batonAlong.add(68.6, {0.25f, 0.4f, 1.f})
        .add(69.6, {1.f, 0.5f, 0.2f})
        .add(71.4, {1.f, 0.5f, 0.3f})
        .add(73.0, {0.1f, 0.2f, 1.f})
        .add(75.4, {0.7f, 0.8f, 0.4f})
        .add(78.4, {0.7f, 0.8f, 0.4f})
        .add(79.5, {0.f, 0.05f, 1.f})
        .add(80.7, {0.1f, 0.f, 1.f})
        .add(81.2, {-0.8f, 0.5f, 0.3f});
}

// Meets a heel on the way to the kerb.
void addFourthWardensFinale(GroupPart& part)
{
    part.commits.add({78.0, loopSeconds});
    part.place.add(68.4, {-0.65f, 0.f, 2.55f})
        .add(71.0, {0.7f, 0.f, 3.4f}, 0.5f)
        .add(74.0, {1.5f, 0.f, 3.1f}, 0.4f)
        .add(76.2, {1.25f, 0.f, 2.1f}, 0.5f)
        .add(77.5, {2.5f, 0.f, 0.45f}, 0.9f)
        .add(78.1, {3.46f, 0.f, 0.03f})
        .add(78.35, {2.9f, -0.02f, 0.17f}, 1.f)
        .add(78.62, {2.1f, lyingDepth, 0.38f}, 0.8f)
        .add(79.2, {1.5f, lyingDepth, 0.54f});
    part.pitch.add(78.11, 0.f)
        .add(78.36, -0.8f, 1.f)
        .add(78.64, onTheBack - 0.05f)
        .add(78.9, onTheBack);
    part.stride.add(76.0, 0.f).add(76.6, 0.7f).add(77.5, 0.6f).add(78.0, 0.f);
    part.flights.add({4, 78.12, loopSeconds, 0.18});
    part.stances.add(70.0, steppingBack(1.f), 0.3f)
        .add(72.4, onGuard(), 0.3f)
        .add(74.6, steppingBack(-1.f), 0.3f)
        .add(76.4, runningFlatOut(0.8f), 0.4f)
        .add(76.9, runningFlatOut(-0.8f), 0.3f)
        .add(77.5, onGuard(), 0.4f)
        .add(78.0, reachingWide(), 0.3f)
        .add(78.09, reachingWide())
        .add(78.24, foldedByTheBlow(), 0.4f)
        .add(78.64, sprawledBack(), 0.1f);
}

// Rushes in and loses both feet.
void addFifthWardensFinale(GroupPart& part)
{
    part.commits.add({73.1, loopSeconds});
    part.place.add(68.6, {0.72f, 0.f, 1.4f})
        .add(70.6, {0.62f, 0.f, 1.85f}, 0.2f)
        .add(72.1, {0.6f, 0.f, 1.8f}, 0.2f)
        .add(73.0, {0.3f, 0.f, 1.08f})
        .add(73.2, {0.28f, 0.f, 1.06f})
        .add(73.42, {0.32f, -0.12f, 1.12f}, 0.8f)
        .add(73.72, {0.4f, lyingDepth - 0.04f, 1.3f});
    part.pitch.add(73.21, 0.f)
        .add(73.46, -0.7f, 1.f)
        .add(73.74, onTheBack - 0.06f)
        .add(73.95, onTheBack);
    part.flights.add({5, 73.22, loopSeconds, 0.15});
    part.stances.add(70.6, steppingBack(1.f), 0.3f)
        .add(72.2, onGuard(), 0.3f)
        .add(72.8, reachingOver(), 0.4f)
        .add(73.2, reachingOver())
        .add(73.42, foldedByTheBlow(), 0.4f)
        .add(73.76, sprawledBack(), 0.1f);
}

// Reaches over Vesper's shoulder from behind and is thrown over it.
void addSixthWardensFinale(GroupPart& part)
{
    part.commits.add({74.6, loopSeconds});
    part.place.add(68.4, {0.3f, 0.f, -4.f})
        .add(72.2, {0.55f, 0.f, -4.1f}, 0.3f)
        .add(73.3, {-0.3f, 0.f, -2.1f}, 0.9f)
        .add(74.4, {-0.3f, 0.f, -0.6f})
        .add(74.9, {-0.28f, 0.f, -0.52f})
        .add(75.14, {-0.24f, 0.52f, -0.3f}, 0.9f)
        .add(75.38, {-0.2f, 0.88f, 0.42f}, 1.f)
        .add(75.6, {-0.18f, 0.24f, 1.55f}, 1.f)
        .add(75.74, {-0.16f, -0.66f, 2.14f}, 0.8f)
        .add(75.86, {-0.15f, lyingDepth, 2.6f}, 0.5f)
        .add(76.8, {-0.1f, lyingDepth, 4.2f});
    part.pitch.add(74.9, 0.f)
        .add(75.14, 0.95f, 1.f)
        .add(75.38, 2.5f, 1.f)
        .add(75.6, 3.95f, 1.f)
        .add(75.8, 2.f * straightAngle + onTheBack);
    part.flights.add({6, 74.92, loopSeconds, 0.2});
    part.stances.add(70.4, steppingBack(1.f), 0.3f)
        .add(72.6, onGuard(), 0.3f)
        .add(73.9, reachingOver(), 0.3f)
        .add(74.9, reachingOver(), 0.1f)
        .add(75.2, carriedOver(), 0.4f)
        .add(75.55, carriedOver(), 0.3f)
        .add(75.86, sprawledBack(), 0.1f);
}

float scattered(int seed)
{
    auto value = std::sin(static_cast<float>(seed) * 12.9898f) * 43758.547f;
    return 2.f * (value - std::floor(value)) - 1.f;
}

// Where a crate of the stack stands, and where it comes to lie.
struct CrateFlight
{
    Vec3 stands;
    float yaw = 0.f;
    Vec3 lies;
    float lyingYaw = 0.f;
    // Over the long side, in quarter turns.
    int rolls = 0;
    double starts = 0.0;
    double lasts = 0.5;
};
} // namespace

void addFinale(GroupPart& part, int fighter)
{
    constexpr auto additions = std::array {&addVespersFinale,
                                           &addFirstWardensFinale,
                                           &addSecondWardensFinale,
                                           &addThirdWardensFinale,
                                           &addFourthWardensFinale,
                                           &addFifthWardensFinale,
                                           &addSixthWardensFinale};
    additions[fighter](part);
}

Vector<Contact> finaleContacts()
{
    using enum Contact::Kind;
    using enum Contact::Part;

    return {{.name = "Vesper's hand under the baton arm",
             .kind = Guard,
             .striker = vesper,
             .part = LeftHand,
             .struck = 2,
             .spot = Spot::RightForearm,
             .time = 69.86,
             .hold = 0.12,
             .comes = 0.2,
             .leaves = 0.26},
            {.name = "Vesper's palm to the back",
             .striker = vesper,
             .part = RightHand,
             .struck = 2,
             .spot = Spot::Back,
             .time = 70.95,
             .hold = 0.04},
            {.name = "Vesper's low sweep",
             .striker = vesper,
             .part = RightFoot,
             .struck = 5,
             .spot = Spot::LeftAnkle,
             .time = 73.2},
            {.name = "Vesper's hold on the reaching arm",
             .kind = Hold,
             .striker = vesper,
             .part = LeftHand,
             .struck = 6,
             .spot = Spot::RightForearm,
             .time = 74.6,
             .hold = 0.78,
             .comes = 0.26,
             .leaves = 0.16},
            {.name = "Vesper's kick off the kerb",
             .striker = vesper,
             .part = RightFoot,
             .struck = 4,
             .spot = Spot::Chest,
             .time = 78.1,
             .hold = 0.05},
            {.name = "Vesper's hand on the thrust",
             .kind = Guard,
             .striker = vesper,
             .part = LeftHand,
             .struck = 3,
             .spot = Spot::RightForearm,
             .time = 80.0,
             .hold = 0.08,
             .comes = 0.2},
            {.name = "Vesper's heel to the back",
             .striker = vesper,
             .part = RightFoot,
             .struck = 3,
             .spot = Spot::Back,
             .time = 80.72,
             .hold = 0.05}};
}

bool isGoneAt(int fighter, double time)
{
    return std::any_of(falls.begin(),
                       falls.end(),
                       [=](const Fall& fall)
                       {
                           return fall.fighter == fighter && time >= fall.breaks
                                  && time < doorwaysFilledFrom;
                       });
}

bool isBackInDoorway(int fighter, double time)
{
    return fighter > warden && time >= doorwaysFilledFrom;
}

Vec3 finaleWipeCentreAt(double time)
{
    static constexpr auto centres = std::array {Vec3 {0.3f, 1.25f, 0.f},
                                                Vec3 {0.2f, 0.12f, 0.8f},
                                                Vec3 {-0.16f, 0.1f, 2.4f},
                                                Vec3 {3.5f, 1.3f, 0.f},
                                                Vec3 {5.3f, 0.6f, -2.65f}};
    auto centre = centres.front();

    for (int i = 0; i < static_cast<int>(falls.size()); ++i)
    {
        if (time >= falls[i].hit)
            centre = centres[i];
    }

    return centre;
}

FragmentShift fragmentShiftAt(int fragment, double since)
{
    if (since < 0.0 || since >= fragmentsLast)
        return {};

    constexpr auto lift = 1.5f;
    constexpr auto drag = 1.6f;

    auto passed = static_cast<float>(since);
    auto way = Vec3 {1.3f * scattered(3 * fragment + 1),
                     lift + 0.9f * scattered(3 * fragment + 2),
                     1.3f * scattered(3 * fragment + 3)};
    auto gone = (1.f - std::exp(-drag * passed)) / drag;
    auto shrinks = 1.f - smoothly(0.25 * fragmentsLast, fragmentsLast, since);

    return {.offset = way * gone,
            .turn = (4.f + 3.f * scattered(fragment + 200)) * passed,
            .size = shrinks};
}

TRS stackedCrateAt(int crate, double time)
{
    constexpr auto high = 0.292f;
    constexpr auto x = 5.5f;
    constexpr auto ground = pavementHeight + 0.01f;
    constexpr auto middle = 0.146f;
    constexpr auto quarter = 0.5f * straightAngle;
    constexpr auto gravity = 9.81f;
    constexpr auto halfWidth = 0.21f;

    static constexpr auto crates = std::array {
        CrateFlight {
            {x, 0.f, -2.32f}, 1.6f, {5.62f, 0.f, -1.72f}, 1.2f, 0, 0.03, 0.35},
        CrateFlight {
            {x, 0.f, -2.98f}, 1.53f, {5.6f, 0.f, -3.62f}, 1.9f, 0, 0.03, 0.35},
        CrateFlight {
            {x, high, -2.33f}, 1.52f, {5.1f, 0.f, -1.16f}, 2.4f, 1, 0.0, 0.5},
        CrateFlight {
            {x, high, -2.97f}, 1.6f, {5.0f, 0.f, -3.98f}, 0.7f, -1, 0.0, 0.52},
        CrateFlight {
            {x, 2.f * high, -2.32f}, 1.56f, {4.4f, 0.f, -1.5f}, 3.5f, 2, 0.01, 0.62},
        CrateFlight {{x, 2.f * high, -2.96f},
                     1.5f,
                     {4.3f, 0.f, -3.5f},
                     -0.6f,
                     -2,
                     0.02,
                     0.66}};

    const auto& flight = crates[crate];
    auto isHit = time >= cratesHit && time < cratesRestacked;
    auto into = isHit ? std::max(time - cratesHit - flight.starts, 0.0) : 0.0;
    auto amount = static_cast<float>(std::min(into / flight.lasts, 1.0));
    auto isOnItsSide = flight.rolls % 2 != 0;

    auto lies = flight.lies;
    lies.y = (lies.x > 5.f ? pavementHeight : 0.f) + 0.01f
             + (isOnItsSide ? halfWidth : middle);
    auto stands = flight.stands + Vec3 {0.f, ground + middle, 0.f};

    auto place = lerp(stands, lies, amount * (1.5f - 0.5f * amount));
    auto lasts = static_cast<float>(flight.lasts);
    place.y = std::lerp(stands.y, lies.y, amount)
              + 0.5f * gravity * lasts * lasts * amount * (1.f - amount);

    auto roll = quarter * static_cast<float>(flight.rolls) * amount;
    auto yaw = std::lerp(flight.yaw, flight.lyingYaw, amount);
    auto rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, yaw)
                    * Quat::fromAxisAngle({1.f, 0.f, 0.f}, roll);

    auto standing = TRS {};
    standing.rotation = rotation;
    standing.translation = place - rotation * Vec3 {0.f, middle, 0.f};
    return standing;
}
} // namespace OverclockDemo
