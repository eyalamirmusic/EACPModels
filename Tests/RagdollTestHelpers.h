#pragma once

#include "PhysicsTestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace RagdollTestHelpers
{
using namespace PhysicsTestHelpers;
using Physics::BoneMode;

inline const Model& fighterModel()
{
    static const auto model = []
    {
        auto result = importGltf(TestHelpers::ownAsset("OverclockMoves.glb"));
        nano::check(result.model.has_value(), result.error);
        return result.model.value_or(Model {});
    }();
    return model;
}

inline Pose takePose(std::string_view take, float seconds)
{
    auto& model = fighterModel();
    return clipPose(model, findAnimation(model, take), seconds);
}

inline Pose fighterMove(float seconds)
{
    return takePose("cmu_135_04", seconds);
}

// A fighter whose take plays on as the world steps.
struct Fighter
{
    Physics::World& world;
    Physics::Ragdoll ragdoll;
    float seconds = 0.f;

    void step(const Pose& pose, const Mat4& placement)
    {
        ragdoll.update(pose, placement, physicsStep);
        world.step(physicsStep);
    }

    void step()
    {
        seconds += physicsStep;
        step(fighterMove(seconds), {});
    }

    void run(float duration)
    {
        for (int i = 0; i < stepsIn(duration); ++i)
            step();
    }

    Physics::Body& bodyOf(int bone) { return world.getBody(ragdoll.getBody(bone)); }

    const Physics::Body& bodyOf(int bone) const
    {
        return world.getBody(ragdoll.getBody(bone));
    }

    Physics::Body& bodyOf(std::string_view joint)
    {
        nano::check(ragdoll.findBone(joint) >= 0, joint);
        return bodyOf(ragdoll.findBone(joint));
    }

    float distanceFromAnimation(int bone) const
    {
        auto& target = ragdoll.getTarget(bone);
        return length(bodyOf(bone).placement.position - target.position);
    }

    float distanceFromAnimation(std::string_view joint) const
    {
        return distanceFromAnimation(ragdoll.findBone(joint));
    }
};

inline Fighter
    placeFighter(Physics::World& world, const Pose& pose, const Mat4& placement = {})
{
    auto ragdoll = Physics::Ragdoll::create(
        world, fighterModel(), Physics::humanoidRagdoll(), pose, placement);
    nano::check(ragdoll.has_value());
    return {.world = world, .ragdoll = std::move(*ragdoll)};
}

// The worst there was over some steps.
struct MotionRecord
{
    void add(const Fighter& fighter)
    {
        auto& ragdoll = fighter.ragdoll;
        for (int i = 0; i < ragdoll.getBoneCount(); ++i)
        {
            auto& body = fighter.bodyOf(i);
            fastest = std::max(fastest, speedOf(body));
            lowest = std::min(lowest, lowestPointOf(body));

            auto joint = ragdoll.getJoint(i);
            if (joint == Physics::noJoint)
                continue;

            auto& parent =
                fighter.world.getBody(fighter.world.getJoint(joint).a.body);
            auto state = fighter.world.measureJoint(joint);
            fastestTurn = std::max(
                fastestTurn, length(body.angularVelocity - parent.angularVelocity));
            separation = std::max(separation, state.separation);
            overLimit = std::max(overLimit, state.overLimit);
        }
    }

    float lowest = 1.f;
    float fastest = 0.f;
    float fastestTurn = 0.f;
    float separation = 0.f;
    float overLimit = 0.f;
};

inline void throwAll(Fighter& fighter, const Vec3& velocity)
{
    for (int i = 0; i < fighter.ragdoll.getBoneCount(); ++i)
        fighter.bodyOf(i).velocity = velocity;
}
} // namespace RagdollTestHelpers
