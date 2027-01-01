#include "HitReaction.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
// How fast a bone returns goes with the root of its strength: that is what rises
// evenly.
float HitReaction::YieldingBone::firmnessNow() const
{
    auto into = std::clamp((elapsed - yield.looseSeconds)
                               / std::max(yield.recoverSeconds, 1e-3f),
                           0.f,
                           1.f);
    auto risen = into * into * (3.f - 2.f * into);
    auto root = std::lerp(std::sqrt(yield.firmness), 1.f, risen);
    return root * root;
}

bool HitReaction::YieldingBone::isFirm() const
{
    return elapsed >= yield.looseSeconds + yield.recoverSeconds;
}

void HitReaction::loosen(int bone, const BoneYield& yield)
{
    auto wanted = yield;
    wanted.firmness = std::clamp(yield.firmness, 0.f, 1.f);

    for (auto& giving: yielding)
    {
        if (giving.bone != bone)
            continue;

        wanted.firmness = std::min(wanted.firmness, giving.firmnessNow());
        giving.yield = wanted;
        giving.elapsed = 0.f;
        return;
    }

    yielding.add({.bone = bone, .yield = wanted});
}

void HitReaction::push(int bone,
                       const Vec3& impulse,
                       const Vec3& point,
                       float seconds)
{
    pushes.add(
        {.bone = bone, .impulse = impulse, .point = point, .duration = seconds});
}

void HitReaction::applyTo(Ragdoll& ragdoll, float seconds)
{
    if (yielding.empty())
        return;

    auto isOver =
        pushes.empty()
        && std::all_of(yielding.begin(),
                       yielding.end(),
                       [](const YieldingBone& giving) { return giving.isFirm(); });

    for (auto& giving: yielding)
    {
        auto firmness = giving.firmnessNow();
        auto pull = !isOver && giving.bone == 0 ? firmness : 0.f;
        ragdoll.setMode(giving.bone, isOver ? BoneMode::Follow : BoneMode::Drive);
        ragdoll.setStrength(giving.bone, isOver ? 1.f : firmness);
        ragdoll.setPull(giving.bone, {.position = pull, .rotation = pull});
        giving.elapsed += seconds;
    }

    if (isOver)
        yielding.clear();
}

void HitReaction::pushBodies(World& world, const Ragdoll& ragdoll, float seconds)
{
    for (auto& push: pushes)
    {
        auto body = ragdoll.getBody(push.bone);

        if (push.elapsed == 0.f)
            push.point = ragdoll.getTarget(push.bone).toLocal(push.point);

        auto lasts = std::max(push.duration, seconds);
        auto share = std::min(seconds, lasts - push.elapsed) / lasts;
        auto at = world.getBody(body).placement.toWorld(push.point);
        world.applyImpulse(body, push.impulse * share, at);
        push.elapsed += seconds;
    }

    auto isSpent = [](const Push& push)
    { return push.elapsed >= push.duration - 1e-5f; };
    pushes.eraseIf(isSpent);
}
} // namespace EACPModels::Physics
