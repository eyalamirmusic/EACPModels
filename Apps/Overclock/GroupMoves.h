#pragma once

#include "FinaleMoves.h"

namespace OverclockDemo
{
// Six Wardens against Vesper, most of it in the slow stretch of the loop, which
// the finale follows.
inline constexpr auto groupFrom = 46.0;
inline constexpr auto groupUntil = finaleFrom;

bool isGroupFighting(double time);

// Where a Warden waits for the group to be called.
Footing doorwayOf(int fighter);

Placement groupPlacementAt(int fighter, double time);
const MotionTrack<Stance>& groupStances(int fighter);
const Vector<FootStep>& groupSteps(int fighter, Side side);
float groupStrideAt(int fighter, double time);
Span<const Flight> groupFlights(int fighter);

Vector<Contact> groupContacts();

// Which way a baton points in its bearer's space, and how firmly the wrist
// holds it there; it lies as the hand does at 0.
struct BatonAim
{
    Vec3 along {0.f, 0.f, 1.f};
    float amount = 0.f;
};

inline constexpr auto batonBearers = std::array {2, 3};
BatonAim batonAimAt(int fighter, double time);

// Broken masonry, picked up, thrown at Vesper and gone.
struct ShardThrow
{
    int thrower = warden;
    double released = 0.0;
    // What it flies through, and when; a Warden's chest if it strikes one.
    Vec3 through;
    double passes = 0.0;
    int struck = -1;
    double gone = 0.0;
};

inline constexpr auto shardThrows =
    std::array {ShardThrow {6, 55.4, {0.35f, 1.5f, -0.6f}, 56.35, -1, 57.0},
                ShardThrow {4, 56.8, {1.05f, 1.2f, -2.9f}, 58.2, -1, 58.7},
                ShardThrow {6, 58.4, {}, 59.4, 3, 59.4},
                ShardThrow {4, 59.3, {1.75f, 1.35f, -0.62f}, 60.3, -1, 60.9},
                ShardThrow {4, 63.0, {-0.8f, 1.5f, 1.75f}, 63.6, -1, 64.5},
                ShardThrow {6, 63.6, {-0.55f, 1.45f, -0.6f}, 64.5, -1, 65.1},
                ShardThrow {6, 65.8, {-0.15f, 1.25f, -1.35f}, 66.6, -1, 67.2}};

// The circuit world showing through at someone's feet; no radius when it does
// not.
struct CircuitPatch
{
    Vec3 centre;
    float radius = 0.f;
};

CircuitPatch circuitPatchAt(double seconds);
} // namespace OverclockDemo
