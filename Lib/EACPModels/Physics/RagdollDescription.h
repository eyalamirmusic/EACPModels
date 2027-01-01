#pragma once

#include "../Common.h"

#include <string>
#include <variant>

namespace EACPModels::Physics
{
// Directions are in the model's space, as it stands in its rest pose.

// Bends one way only. Straight is 0 degrees, and bending `towards` is positive.
struct BendingMotion
{
    Vec3 towards {0.f, 0.f, 1.f};
    float lowestDegrees = 0.f;
    float highestDegrees = 150.f;
};

// Swings in a cone about `centre`, which is the bone's own direction when left
// at zero, and twists about its length either way from the rest pose.
struct SwingingMotion
{
    Vec3 centre {};
    // What the first of the two swings turns about; the second is across it.
    Vec3 axis {1.f, 0.f, 0.f};
    float swingDegrees = 45.f;
    float sideDegrees = 45.f;
    float twistDegrees = 45.f;
};

// A capsule from one of the model's joints to another, that moves with `joint`.
// Lengths are shares of the distance between the two, so that a description
// fits a rig of any size.
struct RagdollBone
{
    std::string joint;
    // Empty: goes on from the bone before it, as far again as that one is long.
    std::string end {};
    // Empty: starts at `joint`.
    std::string start {};
    float radius = 0.2f;
    // How far short of its ends the round caps are centred: below zero is
    // beyond them.
    float startInset = 0.f;
    float endInset = 0.f;
    // Lies flat on y = 0 in the rest pose: a foot, whose joints are above its
    // sole.
    bool liesOnGround = false;
    float massShare = 1.f;
    // How it moves on the bone before it. The first bone has none.
    std::variant<SwingingMotion, BendingMotion> motion {};
};

// Parents come before their children. What a bone hangs from is the nearest of
// its joint's ancestors that has a bone.
struct RagdollDescription
{
    Vector<RagdollBone> bones;
};

// Sixteen bones for a rig with Unreal's joint names (pelvis, spine_01,
// upperarm_l and so on), standing up along y and facing z in its rest pose.
RagdollDescription humanoidRagdoll();
} // namespace EACPModels::Physics
