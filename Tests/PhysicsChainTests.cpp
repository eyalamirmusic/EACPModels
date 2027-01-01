#include "PhysicsTestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
using namespace PhysicsTestHelpers;

namespace
{
using Physics::HangingChains;
using Physics::RoundedSegment;

constexpr auto clothBone = 0.2f;
constexpr auto farBelow = -100.f;
const auto down = Vec3 {0.f, -1.f, 0.f};

int addChainNode(Model& model, const std::string& name, int parent, const TRS& local)
{
    auto index = model.nodes.size();
    auto node = Node {};
    node.name = name;
    node.parent = parent;
    node.local = local;
    model.nodes.add(node);

    if (parent >= 0)
        model.nodes[parent].children.add(index);

    return index;
}

// Bones along their own y, as from Blender: hanging down in the rest pose.
Model costumeModel(int boneCount, const Quat& hanging = turnAboutZ(180.f))
{
    auto model = Model {};
    auto rig = addChainNode(model, "rig", -1, {});
    auto parent = addChainNode(model, "hips", rig, {.translation = {0.f, 1.f, 0.f}});
    auto local = TRS {.translation = {0.f, 0.f, 0.1f}, .rotation = hanging};

    for (int i = 0; i < boneCount; ++i)
    {
        parent = addChainNode(model, "cloth_" + std::to_string(i), parent, local);
        local = {.translation = {0.f, clothBone, 0.f}};
    }

    return model;
}

Physics::ChainDescription looseCloth(int boneCount)
{
    auto description = Physics::ChainDescription {};
    for (int i = 0; i < boneCount; ++i)
        description.joints.add("cloth_" + std::to_string(i));

    description.tip = {0.f, clothBone, 0.f};
    description.restFrequency = 0.f;
    return description;
}

struct Costume
{
    Costume(const Model& modelToUse, const Physics::ChainDescription& description)
        : model(modelToUse)
        , pose(restPose(modelToUse))
    {
        auto created = HangingChains::create(model, {description});
        check(created.has_value());
        chains = std::move(*created);
        chains.placeAt(worldMatrices(model, pose));
    }

    void step()
    {
        chains.step(worldMatrices(model, pose),
                    {.capsules = capsules, .groundHeight = ground},
                    physicsStep);
        measure();
    }

    void run(float seconds)
    {
        for (int i = 0; i < stepsIn(seconds); ++i)
            step();
    }

    void measure()
    {
        auto& points = chains.getPoints(0);
        auto scale = Physics::scaleOf(worldMatrices(model, pose)[1]);

        for (int i = 1; i < points.size(); ++i)
        {
            auto stretch = length(points[i] - points[i - 1]) / (clothBone * scale);
            worstStretch = std::max(worstStretch, std::abs(stretch - 1.f));
            lowest = std::min(lowest, points[i].y);

            for (auto& capsule: capsules)
            {
                auto along = std::clamp(projectOnto(capsule, points[i]), 0.f, 1.f);
                auto depth = capsule.radius - length(points[i] - capsule.at(along));
                deepest = std::max(deepest, depth);
            }
        }
    }

    TRS& rig() { return pose.locals[0]; }
    TRS& hips() { return pose.locals[1]; }
    Vec3 tip() const { return chains.getPoints(0).back(); }
    Vec3 root() const { return chains.getPoints(0).front(); }

    Vec3 direction(int bone) const
    {
        auto& points = chains.getPoints(0);
        return normalize(points[bone + 1] - points[bone]);
    }

    Model model;
    Pose pose;
    HangingChains chains;
    Vector<RoundedSegment> capsules;
    float ground = farBelow;
    float worstStretch = 0.f;
    float lowest = 100.f;
    float deepest = -100.f;
};

float swingOf(const Costume& costume)
{
    return length(costume.tip() - costume.root() - down * (2.f * clothBone));
}
} // namespace

auto tChainsRest = test("PhysicsChains/looseChainHangsStill") = []
{
    for (int bones = 1; bones <= 2; ++bones)
    {
        auto costume =
            Costume {costumeModel(bones, turnAboutZ(120.f)), looseCloth(bones)};
        costume.run(8.f);
        auto before = costume.tip();
        costume.run(0.5f);

        check(length(costume.direction(bones - 1) - down) < 0.02f);
        check(length(costume.tip() - before) < 1e-3f);
        check(costume.worstStretch < 1e-3f);
    }
};

auto tChainsShape = test("PhysicsChains/stiffChainHoldsItsRestShape") = []
{
    auto description = looseCloth(2);
    description.restFrequency = 4.f;
    auto model = costumeModel(2, turnAboutZ(120.f));
    auto costume = Costume {model, description};
    auto rest = turnAboutZ(120.f) * Vec3 {0.f, 1.f, 0.f};
    costume.run(3.f);

    check(dot(costume.direction(0), rest) > 0.97f);
    check(dot(costume.direction(1), rest) > 0.97f);

    costume.hips().rotation = turnAboutZ(40.f);
    costume.run(3.f);
    check(dot(costume.direction(0), turnAboutZ(40.f) * rest) > 0.97f);
};

auto tChainsLag = test("PhysicsChains/chainLagsBehindAndSettles") = []
{
    auto costume = Costume {costumeModel(2), looseCloth(2)};
    costume.run(0.2f);

    for (int i = 0; i < stepsIn(0.3f); ++i)
    {
        costume.hips().translation.x += 5.f * physicsStep;
        costume.step();
    }

    check(costume.tip().x < costume.root().x - 0.15f);
    check(costume.worstStretch < 1e-3f);

    costume.run(6.f);
    check(swingOf(costume) < 0.02f);
};

auto tChainsSpin = test("PhysicsChains/spinningThrowsTheChainOutward") = []
{
    for (auto isStiff: {true, false})
    {
        auto description = looseCloth(2);
        description.outward = {0.f, 0.f, 1.f};
        description.restFrequency = isStiff ? 1.5f : 0.5f;
        description.swayFrequency = isStiff ? 4.f : 2.5f;
        auto costume = Costume {costumeModel(2), description};
        auto outwardOf = [&]
        {
            auto tip = costume.tip();
            return std::hypot(tip.x, tip.z);
        };

        auto before = outwardOf();
        auto angle = 0.f;
        for (int i = 1; i <= stepsIn(1.5f); ++i)
        {
            angle += 10.f * std::min(static_cast<float>(i) * physicsStep * 2.f, 1.f)
                     * physicsStep;
            costume.hips().rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, angle);
            costume.step();
        }

        check(outwardOf() > before + 0.1f);
        check(costume.tip().y > costume.root().y - 1.9f * clothBone);
        check(costume.worstStretch < 1e-3f);
    }
};

auto tChainsFast = test("PhysicsChains/fastParentKeepsLengthsAndStaysTame") = []
{
    for (auto stiffness: {0.f, 3.f})
    {
        auto description = looseCloth(2);
        description.restFrequency = stiffness;
        auto costume = Costume {costumeModel(2), description};
        auto furthest = 0.f;

        for (int i = 0; i < stepsIn(2.f); ++i)
        {
            auto phase = static_cast<float>(i) * physicsStep * 20.f;
            costume.hips().translation = {
                0.5f * std::sin(phase), 1.f + 0.3f * std::cos(1.7f * phase), 0.f};
            costume.hips().rotation =
                Quat::fromAxisAngle({1.f, 0.f, 0.f}, 1.2f * std::sin(phase));
            auto before = costume.tip();
            costume.step();
            if (i > 0)
                furthest = std::max(furthest, length(costume.tip() - before));
        }

        check(costume.worstStretch < 1e-3f);
        check(furthest / physicsStep < 40.f);
        costume.hips().rotation = {};
        costume.run(6.f);
        check(costume.direction(1).y < -0.98f);
    }
};

auto tChainsPush = test("PhysicsChains/capsulePushesTheChainAside") = []
{
    auto costume = Costume {costumeModel(2), looseCloth(2)};
    costume.run(0.2f);

    for (int i = 0; i < stepsIn(0.5f); ++i)
    {
        auto z = -0.4f + 3.f * std::min(static_cast<float>(i) * physicsStep, 0.2f);
        costume.capsules = {
            {.start = {-0.5f, 0.88f, z}, .end = {0.5f, 0.88f, z}, .radius = 0.08f}};
        costume.step();
    }

    costume.run(1.f);
    check(costume.deepest < 1e-3f);
    check(costume.tip().z > 0.2f);
    check(costume.worstStretch < 1e-3f);
};

auto tChainsLie = test("PhysicsChains/chainLiesOnACapsuleUnderIt") = []
{
    auto costume = Costume {costumeModel(2), looseCloth(2)};
    costume.capsules = {
        {.start = {-0.5f, 0.75f, 0.1f}, .end = {0.5f, 0.75f, 0.1f}, .radius = 0.1f}};
    costume.run(4.f);
    auto settled = costume.tip();
    costume.run(0.5f);

    check(length(costume.tip() - settled) < 5e-3f);
    check(costume.deepest < 1e-3f);
    auto middle = costume.chains.getPoints(0)[1];
    check(length(middle - Vec3 {middle.x, 0.75f, 0.1f}) < 0.16f);
};

auto tChainsGround = test("PhysicsChains/noPointGoesUnderTheGround") = []
{
    auto costume = Costume {costumeModel(2), looseCloth(2)};
    costume.ground = 0.f;

    for (int i = 0; i < stepsIn(1.f); ++i)
    {
        auto& height = costume.hips().translation.y;
        height = std::max(height - 5.f * physicsStep, 0.05f);
        costume.step();
    }

    check(costume.lowest > -1e-4f);
    check(costume.lowest < 0.02f);
    check(costume.worstStretch < 1e-3f);
};

auto tChainsTeleport = test("PhysicsChains/teleportCarriesTheChainAlong") = []
{
    auto costume = Costume {costumeModel(2), looseCloth(2)};
    costume.run(2.f);
    costume.hips().translation += Vec3 {6.f, 1.f, -4.f};
    costume.hips().rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 2.5f);
    costume.step();

    check(swingOf(costume) < 0.02f);
    costume.run(0.5f);
    check(swingOf(costume) < 0.02f);
    check(costume.worstStretch < 1e-3f);
};

auto tChainsWrite = test("PhysicsChains/writtenBonesPointAlongTheChain") = []
{
    auto costume = Costume {costumeModel(2, turnAboutZ(140.f)), looseCloth(2)};
    costume.rig() = {.translation = {3.f, 0.2f, -2.f},
                     .rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 1.1f),
                     .scale = {0.95f, 0.95f, 0.95f}};

    for (int i = 1; i <= stepsIn(0.5f); ++i)
    {
        auto angle = 6.f * static_cast<float>(i) * physicsStep;
        costume.hips().rotation = Quat::fromAxisAngle({0.2f, 1.f, 0.1f}, angle);
        costume.step();

        auto written = costume.pose;
        costume.chains.writeTo(written);
        check(
            std::memcmp(&written.locals[0], &costume.pose.locals[0], sizeof(TRS) * 2)
            == 0);

        auto worlds = worldMatrices(costume.model, written);
        auto& points = costume.chains.getPoints(0);
        for (int bone = 0; bone < 2; ++bone)
        {
            auto& world = worlds[2 + bone];
            check(near(world.column(3).xyz(), points[bone], 1e-3f));
            check(near(transformPoint(world, {0.f, clothBone, 0.f}),
                       points[bone + 1],
                       1e-3f));
        }
    }

    costume.chains.placeAt(worldMatrices(costume.model, costume.pose));
    auto written = costume.pose;
    costume.chains.writeTo(written);
    for (int node = 0; node < 4; ++node)
        check(length(Physics::rotationBetween(costume.pose.locals[node].rotation,
                                              written.locals[node].rotation))
              < 1e-3f);
};

auto tChainsSettle = test("PhysicsChains/settledChainStartsWithoutASnap") = []
{
    auto costume = Costume {costumeModel(2, turnAboutZ(120.f)), looseCloth(2)};
    costume.chains.settleAt(
        worldMatrices(costume.model, costume.pose), {.groundHeight = farBelow}, 6.f);
    auto before = costume.tip();
    costume.step();
    check(length(costume.tip() - before) < 1e-3f);
};

auto tChainsPanel = test("PhysicsChains/panelRidesOnARaisedThigh") = []
{
    auto description = looseCloth(2);
    description.restFrequency = 1.5f;
    description.outward = {0.f, 0.f, 1.f};
    description.halfWidth = 0.08f;
    description.inset = 0.06f;
    auto costume = Costume {costumeModel(2), description};

    // As a leg whose hip is where the panel's bones start, sweeping forward past
    // level in a tenth of a second and held there.
    constexpr auto raised = 1.75f;
    auto deepest = 0.f;
    for (int i = 0; i < stepsIn(1.f); ++i)
    {
        auto angle = std::min(static_cast<float>(i) * physicsStep * 17.5f, raised);
        auto along = Vec3 {0.05f, -std::cos(angle), std::sin(angle)};
        auto hip = Vec3 {0.f, 1.f, 0.07f};
        costume.capsules = {
            {.start = hip, .end = hip + along * 0.45f, .radius = 0.075f}};
        costume.step();

        auto above = Vec3 {0.f, std::sin(angle), std::cos(angle)};
        deepest = std::max(deepest, -dot(costume.tip() - hip, above));
    }

    check(deepest < 1e-3f);
    check(costume.direction(1).z > 0.9f);
    check(std::abs(costume.tip().x) < 0.08f);

    costume.capsules = {
        {.start = {0.f, 1.f, 0.07f}, .end = {0.f, 0.55f, 0.07f}, .radius = 0.075f}};
    costume.run(3.f);
    check(costume.direction(1).y < -0.99f);
};

auto tChainsMissing = test("PhysicsChains/chainsThatDoNotFitAreRefused") = []
{
    auto model = costumeModel(2);
    auto missing = looseCloth(3);
    check(!HangingChains::create(model, {missing}));

    auto apart = looseCloth(2);
    apart.joints = {"hips", "cloth_1"};
    check(!HangingChains::create(model, {apart}));

    auto endless = looseCloth(1);
    endless.tip = {};
    check(!HangingChains::create(model, {endless}));

    auto carriedOn = looseCloth(2);
    carriedOn.tip = {};
    auto chains = HangingChains::create(model, {carriedOn});
    check(chains.has_value());
    chains->placeAt(worldMatrices(model));
    check(near(chains->getPoints(0).back(), {0.f, 0.6f, 0.1f}, 1e-4f));
};

auto tChainsScope = test("PhysicsChains/chainsHangFromTheirOwnCharacter") = []
{
    auto model = costumeModel(2);
    auto added = appendModel(model, costumeModel(2));
    auto chains = HangingChains::create(model, {looseCloth(2)}, added.nodes);
    check(chains.has_value());

    auto pose = restPose(model);
    pose.locals[added.nodes].translation = {4.f, 0.f, 0.f};
    chains->placeAt(worldMatrices(model, pose));
    check(near(chains->getPoints(0).front(), {4.f, 1.f, 0.1f}, 1e-4f));

    auto written = pose;
    for (int i = 0; i < 4; ++i)
        written.locals[added.nodes + i].rotation = {};

    chains->writeTo(written);
    check(std::memcmp(&written.locals[0], &pose.locals[0], sizeof(TRS) * added.nodes)
          == 0);
    check(length(Physics::rotationBetween(written.locals[added.nodes + 2].rotation,
                                          pose.locals[added.nodes + 2].rotation))
          < 1e-3f);
};

auto tChainsRepeat = test("PhysicsChains/chainRunsAreBitIdentical") = []
{
    auto swing = []
    {
        auto costume = Costume {costumeModel(2), looseCloth(2)};
        costume.ground = 0.5f;
        for (int i = 0; i < stepsIn(2.f); ++i)
        {
            auto phase = static_cast<float>(i) * 0.15f;
            costume.hips().rotation =
                Quat::fromAxisAngle({0.3f, 1.f, 0.f}, std::sin(phase) * 2.f);
            costume.capsules = {{.start = {-0.3f, 0.7f, std::sin(phase) * 0.3f},
                                 .end = {0.3f, 0.7f, std::cos(phase) * 0.3f},
                                 .radius = 0.07f}};
            costume.step();
        }
        return costume.chains.getPoints(0);
    };

    auto one = swing();
    auto two = swing();
    check(std::memcmp(one.data(), two.data(), sizeof(Vec3) * one.size()) == 0);
};
