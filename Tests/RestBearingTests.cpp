#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

using namespace nano;
using namespace EACPModels;
using TestHelpers::near;

namespace
{
constexpr auto bearingFrame = 1.f / 60.f;
constexpr auto bearingQuarter = std::numbers::pi_v<float> * 0.5f;
constexpr auto bearingAhead = Vec3 {0.f, 0.f, 1.f};

struct Bearing
{
    std::string name = "ahead";
    // From the way the others stand to how this one rests.
    Quat turn {};
    bool isByRoot = false;
};

Vector<Bearing> otherBearings()
{
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto quarter = Quat::fromAxisAngle(up, bearingQuarter);
    auto half = Quat::fromAxisAngle(up, 2.f * bearingQuarter);
    auto zUp = Quat::fromAxisAngle({1.f, 0.f, 0.f}, bearingQuarter);

    return {{.name = "a quarter turn", .turn = quarter},
            {.name = "half a turn", .turn = half},
            {.name = "z up", .turn = zUp},
            {.name = "z up, facing x", .turn = zUp * quarter},
            {.name = "turned by the root", .turn = zUp * half, .isByRoot = true}};
}

struct WalkerJoint
{
    std::string name;
    int parent = -1;
    Vec3 place {};
};

Vector<WalkerJoint> walkerJoints()
{
    return {{"root", -1, {}},
            {"pelvis", 0, {0.f, 0.97f, 0.f}},
            {"spine_01", 1, {0.f, 1.07f, -0.01f}},
            {"spine_02", 2, {0.f, 1.2f, -0.01f}},
            {"spine_03", 3, {0.f, 1.32f, 0.f}},
            {"neck_01", 4, {0.f, 1.5f, 0.02f}},
            {"head", 5, {0.f, 1.6f, 0.05f}},
            {"clavicle_l", 4, {0.03f, 1.44f, 0.02f}},
            {"clavicle_r", 4, {-0.03f, 1.44f, 0.02f}},
            {"upperarm_l", 7, {0.18f, 1.44f, 0.f}},
            {"upperarm_r", 8, {-0.18f, 1.44f, 0.f}},
            {"lowerarm_l", 9, {0.38f, 1.24f, 0.f}},
            {"lowerarm_r", 10, {-0.38f, 1.24f, 0.f}},
            {"hand_l", 11, {0.56f, 1.06f, 0.05f}},
            {"hand_r", 12, {-0.56f, 1.06f, 0.05f}},
            {"thigh_l", 1, {0.1f, 0.92f, 0.f}},
            {"thigh_r", 1, {-0.1f, 0.92f, 0.f}},
            {"calf_l", 15, {0.11f, 0.5f, 0.02f}},
            {"calf_r", 16, {-0.11f, 0.5f, 0.02f}},
            {"foot_l", 17, {0.12f, 0.08f, -0.02f}},
            {"foot_r", 18, {-0.12f, 0.08f, -0.02f}},
            {"ball_l", 19, {0.14f, 0.02f, 0.11f}},
            {"ball_r", 20, {-0.14f, 0.02f, 0.11f}},
            {"eye_l", 6, {0.032f, 1.67f, 0.13f}},
            {"eye_r", 6, {-0.032f, 1.67f, 0.13f}},
            {"index_01_l", 13, {0.62f, 0.99f, 0.09f}},
            {"index_02_l", 25, {0.65f, 0.96f, 0.1f}},
            {"pinky_01_l", 13, {0.62f, 0.99f, 0.02f}},
            {"pinky_02_l", 27, {0.64f, 0.97f, 0.02f}},
            {"hair_01_01", 6, {0.04f, 1.72f, -0.07f}},
            {"hair_01_02", 29, {0.04f, 1.66f, -0.09f}},
            {"hair_01_03", 30, {0.04f, 1.6f, -0.1f}},
            {"hair_02_01", 6, {-0.04f, 1.72f, -0.07f}},
            {"hair_02_02", 32, {-0.04f, 1.66f, -0.09f}},
            {"hair_02_03", 33, {-0.04f, 1.6f, -0.1f}}};
}

// Each joint has axes of its own, as exported ones do.
Quat walkerAxes(int node)
{
    if (node == 0)
        return {};

    auto index = static_cast<float>(node);
    return Quat::fromAxisAngle(normalize(Vec3 {0.3f, 1.f - 0.1f * index, 0.5f}),
                               0.4f + index);
}

Model walker(const Bearing& bearing = {})
{
    auto joints = walkerJoints();
    auto model = Model {};

    for (int i = 0; i < joints.size(); ++i)
    {
        const auto& joint = joints[i];
        auto node = Node {};
        node.name = joint.name;
        node.parent = joint.parent;
        node.local.rotation = walkerAxes(i);
        node.local.translation = joint.place;

        if (joint.parent >= 0)
        {
            auto above = walkerAxes(joint.parent).inverse();
            node.local.rotation = normalize(above * walkerAxes(i));
            node.local.translation =
                above * (joint.place - joints[joint.parent].place);
            model.nodes[joint.parent].children.add(i);
        }

        model.nodes.add(node);
    }

    auto& turned = model.nodes[bearing.isByRoot ? 0 : 1].local;
    turned.rotation = normalize(bearing.turn * turned.rotation);
    turned.translation = bearing.turn * turned.translation;
    return model;
}

const Model& walkedClips()
{
    static const auto model = []
    {
        auto imported = importModel(TestHelpers::ownAsset("HumanMoves.glb"));
        check(imported.model.has_value(), imported.error);
        return imported.model ? *imported.model : Model {};
    }();
    return model;
}

// What is seen of someone, in the world.
struct Seen
{
    Vector<Vec3> places;
    Vector<Vec3> gazes;
};

Vec3 gazeOf(const PoseShaper& shaper, const Model& model, std::string_view eye)
{
    auto node = findNode(model, eye);
    return shaper.rotationOf(node) * walkerAxes(node).inverse() * bearingAhead;
}

Seen seenOf(const Model& model, const Pose& placed)
{
    auto pose = placed;
    auto shaper = PoseShaper {model, pose};
    auto seen = Seen {};

    for (int i = 1; i < model.nodes.size(); ++i)
        seen.places.add(shaper.positionOf(i));

    for (auto eye: {"eye_l", "eye_r"})
        seen.gazes.add(gazeOf(shaper, model, eye));

    return seen;
}

float gazeMissOf(const Model& model, const Pose& placed, const Vec3& target)
{
    auto pose = placed;
    auto shaper = PoseShaper {model, pose};
    auto most = 0.f;

    for (auto eye: {"eye_l", "eye_r"})
    {
        auto way = normalize(target - shaper.positionOf(findNode(model, eye)));
        auto along = dot(gazeOf(shaper, model, eye), way);
        most = std::max(most, std::acos(std::clamp(along, -1.f, 1.f)));
    }

    return most;
}

struct Performed
{
    Vector<Seen> moments;
    float gazeMiss = 0.f;
};

// Stands, looks at something, walks, stops and looks elsewhere.
Performed performedBy(const Model& model)
{
    constexpr auto between = 5;

    auto human = HumanPerformer {model, walkedClips(), {}, 7};
    auto result = Performed {};
    auto target = Vec3 {1.2f, 1.3f, 2.5f};

    auto keep = [&] { result.moments.add(seenOf(model, human.getPlacedPose())); };
    auto go = [&](int frames)
    {
        for (int i = 1; i <= frames; ++i)
        {
            human.advance(bearingFrame);

            if (i % between == 0)
                keep();
        }
    };

    keep();
    human.placeAt({.position = {0.3f, 0.f, -0.2f}, .heading = 0.4f});
    keep();
    human.play("idle", {.loop = TimeSpan {.start = 1.f, .end = 6.f}});
    go(40);
    human.lookAt(target);
    go(90);
    result.gazeMiss = gazeMissOf(model, human.getPlacedPose(), target);
    human.play("walk", {.loop = TimeSpan {.start = 0.25f, .end = 2.93f}});
    go(120);
    human.lookAt({-4.f, 0.5f, 6.f});
    human.play("idle", {.loop = TimeSpan {.start = 1.f, .end = 6.f}});
    go(120);
    return result;
}

const Performed& performedAhead()
{
    static const auto performed = performedBy(walker());
    return performed;
}

struct Furthest
{
    void see(float away, int moment, int which)
    {
        if (away > most)
        {
            most = away;
            where = " at moment " + std::to_string(moment) + " of "
                    + std::to_string(which);
        }
    }

    std::string text() const { return std::to_string(most) + where; }

    float most = 0.f;
    std::string where;
};

auto tBearingPerformer = test("RestBearing/movesAndLooksTheSameHoweverItRests") = []
{
    constexpr auto allowedPlace = 2e-4f;
    constexpr auto allowedGaze = 2e-4f;

    const auto& wanted = performedAhead();

    for (const auto& bearing: otherBearings())
    {
        auto performed = performedBy(walker(bearing));
        auto place = Furthest {};
        auto gaze = Furthest {};

        for (int i = 0; i < wanted.moments.size(); ++i)
        {
            const auto& now = performed.moments[i];
            const auto& then = wanted.moments[i];

            for (int j = 0; j < then.places.size(); ++j)
                place.see(length(now.places[j] - then.places[j]), i, j + 1);

            for (int j = 0; j < then.gazes.size(); ++j)
                gaze.see(length(now.gazes[j] - then.gazes[j]), i, j);
        }

        check(place.most < allowedPlace, bearing.name + ": places " + place.text());
        check(gaze.most < allowedGaze, bearing.name + ": gazes " + gaze.text());
    }
};

auto tBearingLooks = test("RestBearing/looksAtTheTarget") = []
{
    constexpr auto allowed = 0.05f;

    check(performedAhead().gazeMiss < allowed,
          std::to_string(performedAhead().gazeMiss));
};

// A gaze alone, on a pose that was never written by a BodyFit.
auto tBearingGaze = test("RestBearing/gazesAloneFromTheRestPose") = []
{
    constexpr auto allowed = 0.05f;

    for (auto turn: {0.f, 1.f, 2.f})
    {
        auto bearing = Bearing {
            .turn = Quat::fromAxisAngle({0.f, 1.f, 0.f}, turn * bearingQuarter)};
        auto model = walker(bearing);
        auto pose = restPose(model);
        auto gaze = LivingGaze {model};
        auto target = bearing.turn * Vec3 {0.8f, 1.5f, 2.f};
        gaze.lookAt(target);

        for (int i = 0; i < 90; ++i)
            gaze.advance(bearingFrame, pose);

        gaze.applyTo(pose);
        auto miss = gazeMissOf(model, pose, target);
        check(miss < allowed, std::to_string(turn) + ": " + std::to_string(miss));
    }
};

} // namespace
