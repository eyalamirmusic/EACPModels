#pragma once

#include "BodyFit.h"

namespace EACPModels
{
// How far the head turns from the chest, in radians.
struct GazeLimits
{
    float sideways = 1.25f;
    float up = 0.8f;
    float down = 0.7f;
};

struct Gaze
{
    Vec3 target {};
    // 0 leaves the head to the take.
    float weight = 1.f;
    GazeLimits limits {};
    // How much of the take's own turn away from the target stays, up to a few
    // degrees.
    float ownMovement = 0.15f;
    // How much of the turn the chest takes on.
    float chestShare = 0.12f;
};

// Turns the head, the neck and a little of the chest so that the face points at
// the target, which is in the space of the footing, unscaled. As far as the
// limits allow; one further behind than they can follow is let go of. The hands
// stay where they are.
BodyPose lookingAt(const BodyFit& fit, const BodyPose& body, const Gaze& gaze);

// Between the eyes.
BodyPoint eyesPoint();
} // namespace EACPModels
