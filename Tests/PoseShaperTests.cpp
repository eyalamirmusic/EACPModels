#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr auto limbForward = Vec3 {0.f, 0.f, 1.f};

// A leg hanging from a hip under a turned, scaled and moved root.
Model hangingLeg()
{
    auto model = Model {};

    auto addNode = [&](int parent, const TRS& local)
    {
        auto node = Node {};
        node.parent = parent;
        node.local = local;
        model.nodes.add(node);

        if (parent >= 0)
            model.nodes[parent].children.add(model.nodes.size() - 1);
    };

    addNode(-1,
            {{1.f, 2.f, 3.f},
             Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.7f),
             {2.f, 2.f, 2.f}});
    addNode(0, {{0.1f, 0.f, 0.f}, Quat::fromAxisAngle({1.f, 0.f, 0.f}, 0.3f)});
    addNode(1, {{0.f, -0.5f, 0.f}, Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.4f)});
    addNode(2, {{0.f, -0.4f, 0.f}, {}});
    model.scenes.add(Scene {});
    model.scenes[0].roots = {0};
    model.defaultScene = 0;
    return model;
}

Limb legOf(const Model& model)
{
    return makeLimb(model, 1, 2, 3, {1.f, 0.f, 0.f});
}
} // namespace

auto tShaperAgreesWithHierarchy = test("PoseShaper/agreesWithTheWorldMatrices") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    auto worlds = worldMatrices(model, pose);
    auto shaper = PoseShaper {model, pose};
    check(near(shaper.positionOf(3), transformPoint(worlds[3], {}), 1e-4f));
};

auto tShaperReaches = test("PoseShaper/putsALimbsEndOnItsTarget") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    auto target = shaper.positionOf(1) + Vec3 {0.4f, -1.1f, 0.5f};
    shaper.reach(legOf(model), target, limbForward);
    check(near(shaper.positionOf(3), target, 1e-3f));

    auto middle = (shaper.positionOf(1) + target) * 0.5f;
    check(dot(shaper.positionOf(2) - middle, limbForward) > 0.f);
};

auto tShaperReachesStraightUp = test("PoseShaper/reachesTheOppositeWay") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    auto target = shaper.positionOf(1) + Vec3 {0.f, 1.3f, 0.f};
    shaper.reach(legOf(model), target, limbForward);
    check(near(shaper.positionOf(3), target, 1e-3f));
};

auto tShaperOutOfReach = test("PoseShaper/stretchesTowardATargetOutOfReach") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    auto hip = shaper.positionOf(1);
    shaper.reach(legOf(model), hip + Vec3 {0.f, 0.f, 9.f}, {0.f, 1.f, 0.f});
    auto reached = shaper.positionOf(3) - hip;
    check(near(normalize(reached), limbForward, 1e-3f));
    check(near(length(reached), 1.8f, 0.01f));
};

auto tShaperSetsWorld = test("PoseShaper/setsRotationsAndPositionsInModelSpace") = []
{
    auto model = hangingLeg();
    auto pose = restPose(model);
    auto shaper = PoseShaper {model, pose};
    auto turned = Quat::fromAxisAngle({0.f, 0.f, 1.f}, 1.1f);
    auto place = Vec3 {-2.f, 0.5f, 4.f};
    shaper.setPosition(2, place);
    shaper.setRotation(2, turned);
    check(near(shaper.positionOf(2), place, 1e-4f));
    check(near(std::abs(dot(shaper.rotationOf(2), turned)), 1.f, 1e-4f));
};
