#pragma once

#include "../Model/Model.h"

namespace EACPModels
{
struct Pose
{
    Vector<TRS> locals;
    Vector<Vector<float>> weights;
};

Pose restPose(const Model& model);

void applyAnimation(Pose& pose, const Animation& animation, float time);

// Only some of the animation's channels.
void applyChannels(Pose& pose,
                   const Animation& animation,
                   const Vector<AnimationChannel>& channels,
                   float time);

Pose animatedPose(const Model& model, const Animation& animation, float time);

// Turns every joint the short way round, chosen afresh on each call. Where the
// poses are about half a turn apart and one of them moves, that way can change
// from one frame to the next and the joint jumps: blend over time with a
// PoseTransition, which keeps to one way.
Pose blendPoses(const Pose& from, const Pose& to, float amount);

Pose crossfadedPose(const Model& model,
                    const Animation& from,
                    float fromTime,
                    const Animation& to,
                    float toTime,
                    float amount);
} // namespace EACPModels
