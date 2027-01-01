#pragma once

#include "CapturedFight.h"

namespace OverclockDemo
{
// How strongly each part is driven toward the choreography right after a blow at
// full force: 1 is firmly and 0 is limp. Those left out stay on it, and with them
// all they hang from. The feet always do.
struct BodyFirmness
{
    // Where it hits: the whole arm when that is an arm.
    float struck = 0.1f;
    std::optional<float> hips {};
    std::optional<float> waist {};
    std::optional<float> chest {};
    std::optional<float> head {};
    std::optional<float> arms {};
    std::optional<float> legs {};
};

// What a kind of blow does to a body.
struct BlowFeel
{
    // What weighs behind the striking point, so that the impulse is this times
    // its speed and the blow's strength.
    float kilosBehind = 8.f;
    // How far the push is turned from the way the blow travels to straight away
    // from the striker.
    float turnedAway = 0.25f;
    float pushSeconds = 0.035f;
    BodyFirmness firmness {};
    // At full force; a light blow is over in half of it.
    float looseSeconds = 0.1f;
    float recoverSeconds = 0.6f;
};

struct HitSettings
{
    BlowFeel toTrunk {.kilosBehind = 20.f,
                      .firmness = {.struck = 0.04f,
                                   .hips = 0.12f,
                                   .waist = 0.06f,
                                   .chest = 0.06f,
                                   .head = 0.03f,
                                   .arms = 0.08f,
                                   .legs = 0.8f},
                      .looseSeconds = 0.12f,
                      .recoverSeconds = 0.7f};
    BlowFeel toHead {.kilosBehind = 5.f,
                     .firmness = {.struck = 0.04f,
                                  .waist = 0.4f,
                                  .chest = 0.2f,
                                  .head = 0.04f,
                                  .arms = 0.15f},
                     .looseSeconds = 0.1f,
                     .recoverSeconds = 0.6f};
    BlowFeel toGuard {
        .kilosBehind = 1.7f,
        .firmness = {.struck = 0.06f, .chest = 0.4f, .head = 0.4f, .arms = 1.f},
        .looseSeconds = 0.04f,
        .recoverSeconds = 0.16f};
    // The arm of who is blocked, pushed back the way it came.
    BlowFeel toStriker {.kilosBehind = 0.6f,
                        .turnedAway = 0.f,
                        .firmness = {.struck = 0.2f},
                        .looseSeconds = 0.03f,
                        .recoverSeconds = 0.16f};

    // Of the striking point, in metres a second: what counts as full force, and
    // the most a take's own haste adds.
    float fullSpeed = 5.5f;
    float highestSpeed = 10.f;
    // A leg's blow weighs this much more than an arm's.
    float legsWeighMore = 1.8f;
};

struct ArrivingBlow
{
    // The way it travels just before the contact, of length 1.
    Vec3 way {};
    // Straight from the striker to the other, along the ground.
    Vec3 away {};
    float speed = 0.f;
};

ArrivingBlow arrivingBlowOf(const CapturedFight& fight,
                            const CapturedContact& contact);

// What a contact did to one of the two.
struct Impact
{
    int contact = 0;
    int fighter = vesper;
    // For the arm that is stopped by a guard, rather than what a blow hits.
    bool isRebound = false;
    // The node that moves with the bone it hits, and where in the world.
    std::string_view node;
    Vec3 point {};
    Vec3 impulse {};
    float speed = 0.f;
};

// A fighter's body in the world.
struct FightingBody
{
    Physics::Ragdoll ragdoll;
    // Those of the fighter that are recorded.
    Vector<int> nodes;
    Physics::HitReaction reaction {};
};

// Before the bodies, by their places in the cast, are brought up to its time.
Vector<Impact> takeContact(const CapturedFight& fight,
                           int contact,
                           const HitSettings& settings,
                           Vector<FightingBody>& bodies);
} // namespace OverclockDemo
