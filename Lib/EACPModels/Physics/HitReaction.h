#pragma once

#include "Ragdoll.h"

namespace EACPModels::Physics
{
// How a bone gives way to a blow, and gets hold of itself again.
struct BoneYield
{
    // How strongly it is driven at the blow, from 0 to 1, or for the ragdoll's
    // first bone how closely it is pulled to its place.
    float firmness = 0.2f;
    // How long it stays that loose, and then takes to be at full strength.
    float looseSeconds = 0.1f;
    float recoverSeconds = 0.5f;
};

// Lets a ragdoll that follows its animation take a blow, and gives it back to the
// animation afterwards. Every step: applyTo() the ragdoll, Ragdoll::update(),
// pushBodies(), World::step().
class HitReaction
{
public:
    // From the next step on. A bone that already gives way starts over, no firmer
    // than it is by then. The bones never loosened stay on the animation, so
    // loosen all that hangs from one, or what stays holds it in place.
    void loosen(int bone, const BoneYield& yield);

    // An impulse in newton seconds, spread evenly over that long and at least one
    // step. The point is in the world, on the bone as the next update() has it in
    // the animation, and stays with the bone.
    void push(int bone, const Vec3& impulse, const Vec3& point, float seconds);

    void applyTo(Ragdoll& ragdoll, float seconds);
    void pushBodies(World& world, const Ragdoll& ragdoll, float seconds);

    // Until every bone is at full strength and set to follow again: from there
    // Ragdoll::hasJoined() tells when they have arrived.
    bool isUnderWay() const { return !yielding.empty(); }

private:
    struct YieldingBone
    {
        float firmnessNow() const;
        bool isFirm() const;

        int bone = 0;
        BoneYield yield;
        float elapsed = 0.f;
    };

    struct Push
    {
        int bone = 0;
        Vec3 impulse;
        // In the world until the first step it is given in, then on the body.
        Vec3 point;
        float duration = 0.f;
        float elapsed = 0.f;
    };

    Vector<YieldingBone> yielding;
    Vector<Push> pushes;
};
} // namespace EACPModels::Physics
