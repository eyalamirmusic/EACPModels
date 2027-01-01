#pragma once

#include "Pose.h"

namespace EACPModels
{
struct PoseTransitionSettings
{
    // The old motion loses half its speed every this many seconds.
    float halfLife = 0.1f;
    // The fastest a joint carries on turning, in radians a second.
    float maxTurnSpeed = 30.f;
};

// Switches from one animation to another and keeps the momentum of the first:
// the pose last shown carries on at the speed it had, slowing down, while the
// new animation takes over. The old animation is never asked for again.
//
// Pass every frame's pose through apply(), whatever made it, and call start()
// when the poses passed from then on come from something else:
//
//     if (shouldPunch)
//     {
//         player.play(punch);
//         transition.start(0.3f);
//     }
//
//     player.update(deltaSeconds);
//     const auto& pose = transition.apply(player.evaluate(model), deltaSeconds);
//
// Starting again on the way carries on from the pose and speed shown by then.
// A node that moves through the world, such as a root, should already be where
// it is wanted in the incoming poses.
class PoseTransition
{
public:
    explicit PoseTransition(const PoseTransitionSettings& settingsToUse = {});

    // Without a duration, or before the first pose, the next pose is shown as
    // it comes.
    void start(float durationSeconds);

    // The pose to show, valid until the next call.
    const Pose& apply(const Pose& incoming, float deltaSeconds);

    // Forgets all poses, for a cut or a teleport.
    void reset();

    bool isActive() const;

    // How much of the incoming pose is shown, 1 when there is no transition.
    float getAmount() const;

    // The last pose shown, empty before the first.
    const Pose& getPose() const;

private:
    struct NodeMotion
    {
        Vec3 translation;
        Vec3 rotation;
        Vec3 scale;
        Vector<float> weights;
    };

    void measureMotion(const Pose& next, float deltaSeconds);
    Pose blendInto(const Pose& incoming);
    TRS carriedTransform(int node, float seconds) const;
    float carriedWeight(int node, int weight, float seconds) const;
    float carriedSeconds() const;
    Quat blendRotation(int node, const Quat& from, const Quat& to, float amount);

    PoseTransitionSettings settings;
    Pose shown;
    Vector<NodeMotion> motion;
    Pose outgoing;
    Vector<NodeMotion> outgoingMotion;
    Vector<Quat> lastTurns;
    float duration = 0.f;
    float elapsed = 0.f;
};
} // namespace EACPModels
