#pragma once

#include "../Common.h"

namespace EACPModels
{
enum class HandSide
{
    Left,
    Right
};

// Angles in radians, from a finger that is straight and lies flat in the palm's
// plane, whatever way the model holds its fingers in rest.
struct FingerShape
{
    bool operator==(const FingerShape&) const = default;

    // How far each joint bends towards the palm.
    float knuckle = 0.f;
    float middle = 0.f;
    float tip = 0.f;
    // Towards the thumb; negative towards the little finger. 0 is straight on from
    // the hand.
    float spread = 0.f;
};

struct ThumbShape
{
    bool operator==(const ThumbShape&) const = default;

    // How far the thumb points away to the side of the hand, and how far it is
    // swung out in front of the palm to oppose the fingers.
    float out = 0.f;
    float opposed = 0.f;
    // How far its two outer joints bend.
    float middle = 0.f;
    float tip = 0.f;
};

struct HandShape
{
    bool operator==(const HandShape&) const = default;

    FingerShape index;
    FingerShape middle;
    FingerShape ring;
    FingerShape little;
    ThumbShape thumb;

    // How freely the fingers drift, give way to a swing and differ from hand to
    // hand, from 0 to 1.
    float looseness = 1.f;
};

// A hand that does nothing: each finger bends more than the one before it, from
// the index to the little finger, and the thumb rests beside the index.
HandShape relaxedHand();
HandShape openHand();
HandShape fist();
HandShape pointingHand();
// Around a handle about 4 cm thick, which it holds without squeezing.
HandShape looseGrip();
} // namespace EACPModels
