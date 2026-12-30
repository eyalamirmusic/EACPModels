#pragma once

#include "FightMoves.h"
#include "GroupPart.h"

#include <optional>

namespace OverclockDemo
{
// At full speed again: five Wardens go down one by one, and the last one and
// Vesper go back to where the loop starts.
inline constexpr auto finaleFrom = 68.0;

// The five are back in their doorways from here on, while the camera looks the
// other way.
inline constexpr auto doorwaysFilledFrom = 84.2;

// The picture cuts here to the shot that runs on over the seam.
inline constexpr auto lastShotFrom = 84.6;

// What each part does after the slow stretch.
void addFinale(GroupPart& part, int fighter);

Vector<Contact> finaleContacts();

// A Warden who is down breaks into fragments at one moment.
struct Fall
{
    int fighter = warden;
    // When the blow lands that the world changes on.
    double hit = 0.0;
    double breaks = 0.0;
    // Where they lie by then.
    Vec3 lies;
};

inline constexpr auto falls =
    std::array {Fall {2, 70.95, 71.95, {0.9f, 0.2f, 0.f}},
                Fall {5, 73.2, 74.4, {0.45f, 0.2f, 1.5f}},
                Fall {6, 75.8, 77.0, {-0.1f, 0.2f, 4.2f}},
                Fall {4, 78.1, 79.5, {1.2f, 0.2f, 0.6f}},
                Fall {3, 81.0, 82.1, {4.9f, 0.5f, -2.65f}}};

// Broken up, and not yet back in the doorway.
bool isGoneAt(int fighter, double time);
bool isBackInDoorway(int fighter, double time);

// Where the world changes from, for the last blow that landed.
Vec3 finaleWipeCentreAt(double time);

struct FragmentShift
{
    Vec3 offset;
    float turn = 0.f;
    // Of its full size.
    float size = 0.f;
};

inline constexpr auto fragmentCount = 44;
inline constexpr auto fragmentsLast = 1.15;

// How far one has flown, `since` seconds after the body broke up.
FragmentShift fragmentShiftAt(int fragment, double since);

// The stack by the east wall that the last of the five goes through.
inline constexpr auto stackedCrates = 6;
inline constexpr auto cratesHit = 81.0;
// Well into the last shot, which looks away from them all the way.
inline constexpr auto cratesRestacked = 88.0;

TRS stackedCrateAt(int crate, double time);
} // namespace OverclockDemo
