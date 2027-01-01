#include "RagdollTestHelpers.h"

#include <cstring>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
using namespace RagdollTestHelpers;

namespace
{
constexpr auto castTake = "cmu_135_04";
constexpr auto rigName = "vesper_rig";

struct CastMember
{
    int firstNode = 0;
    TRS rig;
    float takeStart = 0.f;
};

struct CastModel
{
    Model model;
    Array<CastMember, 2> members;
};

const CastModel& castOfTwo()
{
    static const auto cast = []
    {
        auto result = CastModel {.model = fighterModel(), .members = {}};
        auto added = appendModel(result.model, fighterModel());
        result.members[0].rig = {.translation = {-1.5f, 0.f, 0.5f},
                                 .rotation =
                                     Quat::fromAxisAngle({0.f, 1.f, 0.f}, -0.7f)};
        result.members[1] = {
            .firstNode = added.nodes,
            .rig = {.translation = {2.f, 0.f, -1.f},
                    .rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 2.1f),
                    .scale = {0.8f, 0.8f, 0.8f}},
            .takeStart = 0.4f};
        return result;
    }();
    return cast;
}

Pose castPose(float seconds)
{
    auto& cast = castOfTwo();
    auto pose = restPose(cast.model);

    for (auto& member: cast.members)
    {
        auto own = takePose(castTake, member.takeStart + seconds);
        for (int i = 0; i < own.locals.size(); ++i)
            pose.locals[member.firstNode + i] = own.locals[i];

        pose.locals[findNode(cast.model, rigName, member.firstNode)] = member.rig;
    }

    return pose;
}

Fighter placeMember(Physics::World& world, const CastMember& member)
{
    auto ragdoll = Physics::Ragdoll::create(world,
                                            castOfTwo().model,
                                            Physics::humanoidRagdoll(),
                                            castPose(0.f),
                                            {},
                                            {},
                                            member.firstNode);
    check(ragdoll.has_value());
    return {.world = world, .ragdoll = std::move(*ragdoll)};
}

Mat4 placeOf(const CastMember& member)
{
    auto& rig = member.rig;
    return Mat4::fromTRS(rig.translation, rig.rotation, rig.scale);
}

// The same character alone in a model, with the rig node's place given from
// outside.
Fighter placeAlone(Physics::World& world, const CastMember& member)
{
    return placeFighter(
        world, takePose(castTake, member.takeStart), placeOf(member));
}

// The front left panel, the front right, and the two behind.
Vector<Physics::ChainDescription> wardenSkirt()
{
    auto panels = Vector<Physics::ChainDescription> {};
    for (auto isFront: {true, false})
    {
        for (auto* side: {"_l", "_r"})
        {
            auto name = std::string {isFront ? "skirt_front" : "skirt_back"} + side;
            panels.add({.joints = {name + "_01", name + "_02"},
                        .tip = {0.f, 0.166f, 0.f},
                        .restFrequency = 1.5f,
                        .damping = 3.f,
                        .outward = {0.f, 0.f, isFront ? 1.f : -1.f},
                        .halfWidth = 0.08f,
                        .inset = isFront ? 0.075f : 0.055f});
        }
    }
    return panels;
}

bool sameLocals(const Pose& a, const Pose& b, int first, int count)
{
    return std::memcmp(&a.locals[first], &b.locals[first], sizeof(TRS) * count) == 0;
}
} // namespace

auto tCastFollow = test("PhysicsCast/eachRagdollFollowsItsOwnCharacter") = []
{
    auto& cast = castOfTwo();
    auto nodeCount = fighterModel().nodes.size();

    for (int which = 0; which < 2; ++which)
    {
        auto& member = cast.members[which];
        auto world = emptySpace();
        auto other = placeMember(world, cast.members[1 - which]);
        auto fighter = placeMember(world, member);
        auto lonelyWorld = emptySpace();
        auto alone = placeAlone(lonelyWorld, member);

        for (int i = 1; i <= 10; ++i)
        {
            auto seconds = static_cast<float>(i) * physicsStep;
            auto pose = castPose(seconds);
            other.ragdoll.update(pose, {}, physicsStep);
            fighter.step(pose, {});
            alone.step(takePose(castTake, member.takeStart + seconds),
                       placeOf(member));

            for (int bone = 0; bone < fighter.ragdoll.getBoneCount(); ++bone)
            {
                auto capsule = fighter.ragdoll.getCapsule(bone);
                auto expected = alone.ragdoll.getCapsule(bone);
                check(near(capsule.start, expected.start, 1e-3f));
                check(near(capsule.end, expected.end, 1e-3f));
                check(near(capsule.radius, expected.radius, 1e-4f));
            }

            auto read = pose;
            for (int node = 0; node < nodeCount; ++node)
            {
                auto& local = read.locals[member.firstNode + node];
                auto isBone =
                    fighter.ragdoll.findBone(fighterModel().nodes[node].name) >= 0;
                if (isBone)
                    local.rotation = {};
            }

            fighter.ragdoll.writeTo(read, {});
            check(sameLocals(
                read, pose, cast.members[1 - which].firstNode, nodeCount));

            for (int node = 0; node < nodeCount; ++node)
            {
                auto& before = pose.locals[member.firstNode + node];
                auto& after = read.locals[member.firstNode + node];
                check(near(before.translation, after.translation, 1e-4f));
                check(
                    length(Physics::rotationBetween(before.rotation, after.rotation))
                    < 2e-3f);
            }
        }
    }
};

auto tCastFall = test("PhysicsCast/limpScaledCharacterRestsOnTheGround") = []
{
    auto& cast = castOfTwo();
    auto world = worldWithGround();
    auto standing = placeMember(world, cast.members[0]);
    auto falling = placeMember(world, cast.members[1]);
    falling.ragdoll.setMode(BoneMode::Limp);

    auto record = MotionRecord {};
    auto pose = castPose(0.f);
    for (int i = 0; i < stepsIn(4.f); ++i)
    {
        standing.ragdoll.update(pose, {}, physicsStep);
        falling.step(pose, {});
        record.add(falling);
    }

    check(record.lowest > -0.02f);
    check(record.separation < 0.01f);

    for (int bone = 0; bone < falling.ragdoll.getBoneCount(); ++bone)
    {
        check(speedOf(falling.bodyOf(bone)) < 0.1f);
        check(falling.bodyOf(bone).placement.position.y < 0.5f);
        check(standing.distanceFromAnimation(bone) < 1e-4f);
    }

    auto drawn = pose;
    falling.ragdoll.writeTo(drawn, {});
    auto worlds = worldMatrices(cast.model, drawn);
    auto pelvis = findNode(cast.model, "pelvis", cast.members[1].firstNode);
    auto hips = falling.ragdoll.getCapsule(falling.ragdoll.findBone("pelvis"));
    check(length(worlds[pelvis].column(3).xyz() - hips.at(0.5f)) < 0.15f);
    check(near(Physics::scaleOf(worlds[pelvis]), 0.8f, 1e-3f));
};

auto tCastSkirt = test("PhysicsCast/skirtRidesOnTheWardensThighs") = []
{
    auto imported = importGltf(ownAsset("OverclockWardenLight.glb"));
    check(imported.model.has_value());
    auto& model = *imported.model;
    auto pose = restPose(model);
    pose.locals[findNode(model, "warden_rig")] = castOfTwo().members[1].rig;

    auto world = worldWithGround();
    auto ragdoll =
        Physics::Ragdoll::create(world, model, Physics::humanoidRagdoll(), pose);
    auto chains = Physics::HangingChains::create(model, wardenSkirt());
    check(ragdoll.has_value() && chains.has_value());

    auto thigh = findNode(model, "thigh_l");
    auto calf = findNode(model, "calf_l");
    auto standing = pose;

    auto capsulesOf = [&]
    {
        auto capsules = Vector<Physics::RoundedSegment> {};
        for (auto joint: {"pelvis", "thigh_l", "calf_l", "thigh_r", "calf_r"})
            capsules.add(ragdoll->getCapsule(ragdoll->findBone(joint)));
        return capsules;
    };

    auto capsules = capsulesOf();
    chains->settleAt(worldMatrices(model, pose), {.capsules = capsules});
    auto written = pose;
    chains->writeTo(written);
    for (int node = 0; node < pose.locals.size(); ++node)
        check(length(Physics::rotationBetween(pose.locals[node].rotation,
                                              written.locals[node].rotation))
              < 0.25f);

    constexpr auto raised = 1.7f;
    for (int i = 1; i <= stepsIn(1.f); ++i)
    {
        auto angle = std::min(static_cast<float>(i) * physicsStep * 15.f, raised);
        pose = standing;
        auto shaper = PoseShaper {model, pose};
        auto side =
            shaper.rotationOf(findNode(model, "warden_rig")) * Vec3 {1.f, 0.f, 0.f};
        shaper.turn(thigh, Quat::fromAxisAngle(side, -angle));

        ragdoll->update(pose, {}, physicsStep);
        world.step(physicsStep);
        capsules = capsulesOf();
        chains->step(
            worldMatrices(model, pose), {.capsules = capsules}, physicsStep);
    }

    auto worlds = worldMatrices(model, pose);
    auto hip = worlds[thigh].column(3).xyz();
    auto along = normalize(worlds[calf].column(3).xyz() - hip);
    auto onThigh = chains->getPoints(0).back() - hip;
    check(dot(onThigh, along) > 0.15f);
    check((onThigh - along * dot(onThigh, along)).y > 0.f);

    auto& otherSide = chains->getPoints(1);
    check(otherSide.back().y < otherSide.front().y - 0.2f);
};

auto tCastDrive = test("PhysicsCast/drivenScaledCharacterTracksItsTake") = []
{
    auto world = worldWithGround();
    auto fighter = placeMember(world, castOfTwo().members[1]);
    fighter.ragdoll.setMode(BoneMode::Drive);
    fighter.ragdoll.setPull(0, {.position = 1.f, .rotation = 1.f});

    auto furthest = 0.f;
    for (int i = 1; i <= stepsIn(1.f); ++i)
    {
        fighter.step(castPose(static_cast<float>(i) * physicsStep), {});
        for (int bone = 0; bone < fighter.ragdoll.getBoneCount(); ++bone)
            furthest = std::max(furthest, fighter.distanceFromAnimation(bone));
    }

    check(furthest < 0.12f);
};
