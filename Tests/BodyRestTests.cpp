#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>

using namespace nano;
using namespace EACPModels;
using TestHelpers::near;

namespace
{
constexpr auto quarterTurn = std::numbers::pi_v<float> * 0.5f;
constexpr auto restTakeSeconds = 2.f;
constexpr auto restTakeKeys = 9;

// How a person was exported: each place is turned, scaled and lifted, in the joints
// themselves or by the node above them.
struct Export
{
    Vec3 placed(const Vec3& place) const
    {
        return turn * ((place + Vec3 {0.f, lift, 0.f}) * scale);
    }

    std::string name = "as it is";
    Quat turn {};
    float scale = 1.f;
    float lift = 0.f;
    bool isByRoot = false;
};

struct Build
{
    float legs = 1.f;
    // Turns the axes of each joint in another way.
    float axes = 0.4f;
    bool hasFeetMesh = true;
};

const Build performerBuild {};
const Build characterBuild {.legs = 1.25f, .axes = 1.3f};

Vector<Export> exports()
{
    auto up = Vec3 {0.f, 1.f, 0.f};
    auto right = Vec3 {1.f, 0.f, 0.f};
    auto quarter = Quat::fromAxisAngle(up, quarterTurn);
    auto half = Quat::fromAxisAngle(up, 2.f * quarterTurn);
    auto zUp = Quat::fromAxisAngle(right, quarterTurn);

    return {{.name = "a quarter turn", .turn = quarter},
            {.name = "half a turn", .turn = half},
            {.name = "z up", .turn = zUp},
            {.name = "z up, facing x", .turn = zUp * quarter},
            {.name = "soles below", .lift = -0.9f},
            {.name = "soles above", .lift = 0.2f},
            {.name = "centimetres", .scale = 100.f},
            {.name = "turned by the root", .turn = zUp, .isByRoot = true},
            {.name = "all of it",
             .turn = half * zUp,
             .scale = 100.f,
             .lift = -0.9f,
             .isByRoot = true}};
}

Vec3 restPlaceOf(BodyJoint joint, float legs)
{
    using enum BodyJoint;

    auto isRight = mirrored(joint) < joint;
    auto hips = 0.92f * legs;
    auto place = Vec3 {};

    switch (isRight ? mirrored(joint) : joint)
    {
        case Pelvis:
            place = {0.f, hips + 0.05f, 0.f};
            break;
        case LowerSpine:
            place = {0.f, hips + 0.15f, -0.01f};
            break;
        case MiddleSpine:
            place = {0.f, hips + 0.28f, -0.01f};
            break;
        case UpperSpine:
            place = {0.f, hips + 0.4f, 0.f};
            break;
        case Neck:
            place = {0.f, hips + 0.58f, 0.02f};
            break;
        case Head:
            place = {0.f, hips + 0.68f, 0.05f};
            break;
        case LeftClavicle:
            place = {0.03f, hips + 0.52f, 0.02f};
            break;
        case LeftUpperArm:
            place = {0.18f, hips + 0.52f, 0.f};
            break;
        case LeftLowerArm:
            place = {0.38f, hips + 0.32f, 0.f};
            break;
        case LeftHand:
            place = {0.56f, hips + 0.14f, 0.05f};
            break;
        case LeftThigh:
            place = {0.1f, hips, 0.f};
            break;
        case LeftCalf:
            place = {0.11f, 0.08f + 0.42f * legs, 0.02f};
            break;
        case LeftFoot:
            place = {0.12f, 0.08f, -0.02f};
            break;
        default:
            place = {0.14f, 0.02f, 0.11f};
            break;
    }

    return isRight ? Vec3 {-place.x, place.y, place.z} : place;
}

Quat axesOf(BodyJoint joint, float axes)
{
    auto index = static_cast<float>(joint);
    return Quat::fromAxisAngle({0.3f, 1.f - 0.1f * index, 0.5f}, axes + index);
}

// How far the joint is turned from rest at some time of the take.
Quat takeTurnOf(BodyJoint joint, float time)
{
    auto index = static_cast<float>(joint);
    auto heading = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.6f * time);
    auto swing = Quat::fromAxisAngle({1.f, 0.2f * index, 0.3f},
                                     0.4f * std::sin(2.f * time + index));
    return heading * swing;
}

Vec3 takePelvisAt(float time)
{
    return Vec3 {0.3f + 0.2f * time, -0.05f * time, 0.1f + 0.7f * time}
           + restPlaceOf(BodyJoint::Pelvis, 1.f);
}

TRS rootOf(const Export& as)
{
    if (!as.isByRoot)
        return {};

    return {.translation = as.placed({}),
            .rotation = as.turn,
            .scale = {as.scale, as.scale, as.scale}};
}

Export withoutRoot(const Export& as)
{
    return as.isByRoot ? Export {} : as;
}

int nodeOfJoint(BodyJoint joint)
{
    return static_cast<int>(joint) + 1;
}

void addFeetMesh(Model& model, const Build& build, const Export& as)
{
    auto worlds = worldMatrices(model);
    auto skin = Skin {};
    auto primitive = Primitive {};
    auto soles = Array<BodyJoint, 2> {BodyJoint::LeftFoot, BodyJoint::RightBall};

    for (auto joint: soles)
    {
        auto place = restPlaceOf(joint, build.legs);

        for (auto height: {0.f, 0.05f})
        {
            auto vertex = Vertex {};
            vertex.position = as.placed({place.x, height, place.z});
            vertex.joints[0] = static_cast<std::uint16_t>(skin.joints.size());
            vertex.weights = {1.f, 0.f, 0.f, 0.f};
            primitive.vertices.add(vertex);
        }

        skin.joints.add(nodeOfJoint(joint));
        skin.inverseBindMatrices.add(worlds[nodeOfJoint(joint)].inverted());
    }

    auto mesh = Mesh {};
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);
    model.skins.add(skin);

    auto node = Node {};
    node.name = "boots";
    node.meshIndex = 0;
    node.skinIndex = 0;
    model.nodes.add(node);
}

void addKeys(Animation& animation,
             BodyJoint joint,
             AnimationPath path,
             const Vector<float>& values)
{
    auto sampler = AnimationSampler {};
    sampler.components = path == AnimationPath::Rotation ? 4 : 3;
    sampler.values = values;

    for (int i = 0; i < restTakeKeys; ++i)
        sampler.times.add(restTakeSeconds * static_cast<float>(i)
                          / static_cast<float>(restTakeKeys - 1));

    animation.channels.add({.samplerIndex = animation.samplers.size(),
                            .nodeIndex = nodeOfJoint(joint),
                            .path = path});
    animation.samplers.add(sampler);
}

void addTake(Model& model, const Build& build, const Export& as)
{
    auto animation = Animation {};
    animation.name = "take";

    auto rotationAt = [&](BodyJoint joint, float time)
    { return as.turn * takeTurnOf(joint, time) * axesOf(joint, build.axes); };

    for (auto joint: bodyJoints())
    {
        auto rotations = Vector<float> {};
        auto last = Quat {};

        for (int i = 0; i < restTakeKeys; ++i)
        {
            auto time = restTakeSeconds * static_cast<float>(i)
                        / static_cast<float>(restTakeKeys - 1);
            auto parent = parentOf(joint);
            auto above = parent ? rotationAt(*parent, time) : Quat {};
            auto turn = normalize(above.inverse() * rotationAt(joint, time));

            if (i > 0 && dot(turn, last) < 0.f)
                turn = {-turn.x, -turn.y, -turn.z, -turn.w};

            last = turn;

            for (auto value: {turn.x, turn.y, turn.z, turn.w})
                rotations.add(value);
        }

        addKeys(animation, joint, AnimationPath::Rotation, rotations);
    }

    auto places = Vector<float> {};

    for (int i = 0; i < restTakeKeys; ++i)
    {
        auto place = as.placed(takePelvisAt(restTakeSeconds * static_cast<float>(i)
                                            / static_cast<float>(restTakeKeys - 1)));

        for (auto value: {place.x, place.y, place.z})
            places.add(value);
    }

    addKeys(animation, BodyJoint::Pelvis, AnimationPath::Translation, places);
    model.animations.add(animation);
}

Model person(const Build& build, const Export& as = {})
{
    auto model = Model {};
    auto root = Node {};
    root.name = "root";
    root.local = rootOf(as);
    model.nodes.add(root);

    auto baked = withoutRoot(as);

    for (auto joint: bodyJoints())
    {
        auto parent = parentOf(joint);
        auto above = parent ? baked.turn * axesOf(*parent, build.axes) : Quat {};
        auto from =
            parent ? baked.placed(restPlaceOf(*parent, build.legs)) : Vec3 {};
        auto place = baked.placed(restPlaceOf(joint, build.legs));

        auto node = Node {};
        node.name = nodeNameOf(joint);
        node.parent = parent ? nodeOfJoint(*parent) : 0;
        node.local.rotation =
            normalize(above.inverse() * baked.turn * axesOf(joint, build.axes));
        node.local.translation = above.inverse() * (place - from);
        model.nodes[node.parent].children.add(model.nodes.size());
        model.nodes.add(node);
    }

    if (build.hasFeetMesh)
        addFeetMesh(model, build, as);

    addTake(model, build, baked);
    return model;
}

// Where the joints are in the world as the take goes on from a mark, in metres.
Vector<Vec3> performedPlaces(const Model& source, const Model& target, float scale)
{
    auto take = MotionTake {source, 0};
    auto fit = BodyFit {source, target};
    auto mark = Footing {.position = Vec3 {2.f, 0.f, -1.f} * scale, .heading = 0.7f};
    auto result = Vector<Vec3> {};

    for (auto time: {0.f, 0.6f, 1.3f, restTakeSeconds})
    {
        auto moment = take.at(time);
        auto footing = travelledFrom(
            mark, take.footingAt(0.f), moment.footing, fit.getTravelScale());
        auto pose = restPose(target);
        fit.write(pose, moment.body, footing);
        auto shaper = PoseShaper {target, pose};
        auto places = fit.placesOf(moment.body);

        for (auto joint: bodyJoints())
        {
            auto place = shaper.positionOf(nodeOfJoint(joint));
            check(near(place, footing.toWorld(places.of(joint)), 2e-4f * scale));
            result.add(place / scale);
        }
    }

    return result;
}

void checkSamePlaces(const Vector<Vec3>& places,
                     const Vector<Vec3>& wanted,
                     const std::string& what,
                     float allowed = 5e-4f)
{
    check(places.size() == wanted.size(), what);
    auto furthest = 0.f;

    for (int i = 0; i < places.size(); ++i)
        furthest = std::max(furthest, length(places[i] - wanted[i]));

    check(furthest < allowed, what + ": " + std::to_string(furthest));
}

BodyRest restOf(const Model& model)
{
    return findBodyRest(model, makeBodyRig(model));
}

void checkSameTurn(const Quat& a, const Quat& b, const std::string& what)
{
    check(std::abs(dot(a, b)) > 0.99999f, what);
}

// Checks that a character whose rest cannot be told stands as if it faced +z.
void checkUntold(const Model& model, RestFinding finding)
{
    auto rest = restOf(model);
    check(rest.finding == finding);
    check(rest.isUnturned());
    check(rest.soleHeight == 0.f);
    check(BodyFit {person(performerBuild), model}.getTargetRest().finding
          == finding);
}

void swapNames(Model& model, BodyJoint left)
{
    std::swap(model.nodes[nodeOfJoint(left)].name,
              model.nodes[nodeOfJoint(mirrored(left))].name);
}
} // namespace

auto tRestUpright = test("BodyRest/facingAheadIsExactlyUnturned") = []
{
    for (auto build: {performerBuild, characterBuild, Build {.hasFeetMesh = false}})
    {
        auto model = person(build);
        auto rig = makeBodyRig(model);
        auto rest = restOf(model);
        check(rest.isFound());
        check(rest.turn == Quat {});
        check(rest.soleHeight == 0.f);

        auto inBody = rest.rigInBody(rig);

        for (auto joint: bodyJoints())
        {
            check(inBody.positionOf(joint) == rig.positionOf(joint));
            check(inBody.rotationOf(joint) == rig.rotationOf(joint));
        }
    }
};

auto tRestFound = test("BodyRest/findsTheWayUpAndTheSoles") = []
{
    for (const auto& as: exports())
    {
        auto rest = restOf(person(performerBuild, as));
        check(rest.isFound(), as.name);
        checkSameTurn(rest.turn, as.turn, as.name);
        check(near(rest.soleHeight, as.lift * as.scale, 1e-4f * as.scale), as.name);
    }
};

auto tRestBetweenAxes = test("BodyRest/facesBetweenTheAxes") = []
{
    auto turn = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.7f);
    auto rest = restOf(person(performerBuild, {.turn = turn}));
    check(rest.isFound());
    checkSameTurn(rest.turn, turn, "between the axes");
};

auto tRestJointsOnly = test("BodyRest/judgesTheSolesWithoutAMesh") = []
{
    auto build = Build {.hasFeetMesh = false};
    auto rest = restOf(person(build, {.scale = 100.f, .lift = -0.9f}));
    check(near(rest.soleHeight, -90.f, 3.f));
    check(restOf(person(build, {.lift = 0.03f})).soleHeight == 0.f);
};

auto tRestOwnAssets = test("BodyRest/ownCharactersAreUnturned") = []
{
    for (const auto* file: {"OverclockMoves.glb",
                            "OverclockWardenLight.glb",
                            "OverclockVesperLight.glb",
                            "HumanMoves.glb",
                            "HumanLight.glb"})
    {
        auto loaded = importGltf(TestHelpers::ownAsset(file));
        check(loaded.model.has_value(), file);
        auto rest = restOf(*loaded.model);
        check(rest.isFound(), file);
        check(rest.isUnturned(), file);
        check(rest.soleHeight == 0.f,
              std::string {file} + ": " + std::to_string(rest.soleHeight));
    }
};

auto tRestUntold = test("BodyRest/saysWhenItCannotBeTold") = []
{
    checkUntold(Model {}, RestFinding::JointsMissing);

    auto headless = person(performerBuild);

    for (auto joint: {BodyJoint::UpperSpine, BodyJoint::Neck, BodyJoint::Head})
        headless.nodes[nodeOfJoint(joint)].name = "bone";

    checkUntold(headless, RestFinding::JointsMissing);

    auto folded = person(performerBuild);

    for (auto& node: folded.nodes)
        node.local.translation = {};

    checkUntold(folded, RestFinding::Unclear);

    auto crossed = person(performerBuild);
    swapNames(crossed, BodyJoint::LeftThigh);
    checkUntold(crossed, RestFinding::Contradictory);

    auto swapped = person(performerBuild, {.lift = -0.9f});

    for (auto joint: bodyJoints())
    {
        if (joint < mirrored(joint))
            swapNames(swapped, joint);
    }

    checkUntold(swapped, RestFinding::Contradictory);
};

auto tFitSources = test("BodyFit/takesFromAnySourceRest") = []
{
    auto target = person(characterBuild);
    auto wanted = performedPlaces(person(performerBuild), target, 1.f);

    for (const auto& as: exports())
        checkSamePlaces(performedPlaces(person(performerBuild, as), target, 1.f),
                        wanted,
                        as.name);
};

auto tFitTargets = test("BodyFit/writesToAnyTargetRest") = []
{
    auto source = person(performerBuild);
    auto wanted = performedPlaces(source, person(characterBuild), 1.f);

    for (const auto& as: exports())
        checkSamePlaces(
            performedPlaces(source, person(characterBuild, as), as.scale),
            wanted,
            as.name);
};

auto tFitBoth = test("BodyFit/sourceAndTargetRestApart") = []
{
    auto wanted =
        performedPlaces(person(performerBuild), person(characterBuild), 1.f);
    auto all = exports();

    for (int i = 0; i < all.size(); ++i)
    {
        const auto& source = all[i];
        const auto& target = all[(i + 2) % all.size()];
        checkSamePlaces(performedPlaces(person(performerBuild, source),
                                        person(characterBuild, target),
                                        target.scale),
                        wanted,
                        source.name + " to " + target.name);
    }
};

auto tFitStands = test("BodyFit/standsOnTheFootingFacingAhead") = []
{
    auto source = person(performerBuild);
    auto upright = makeBodyRig(person(characterBuild));

    for (const auto& as: exports())
    {
        auto target = person(characterBuild, as);
        auto fit = BodyFit {source, target};
        auto pose = restPose(target);
        auto standing =
            BodyPose {.pelvis = restPlaceOf(BodyJoint::Pelvis, performerBuild.legs)};
        fit.write(pose, standing, {});
        auto shaper = PoseShaper {target, pose};

        for (auto joint: {BodyJoint::LeftFoot, BodyJoint::RightFoot})
        {
            auto place = shaper.positionOf(nodeOfJoint(joint)) / as.scale;
            check(near(place.y, upright.positionOf(joint).y, 1e-3f), as.name);
            check(place.x * upright.positionOf(joint).x > 0.f, as.name);
        }

        check(pose.locals[0].rotation == target.nodes[0].local.rotation);
        check(pose.locals[0].translation == target.nodes[0].local.translation);
    }
};

auto tFitHinges = test("BodyFit/hingesAndHeelsOfAnyTargetRest") = []
{
    auto source = person(performerBuild);
    auto body = MotionTake {source, 0}.at(1.f).body;
    auto upright = person(characterBuild);
    auto wanted = BodyFit {source, upright};

    for (const auto& as: exports())
    {
        auto target = person(characterBuild, as);
        auto fit = BodyFit {source, target};

        for (auto limb: bodyLimbs())
            check(near(fit.hingeOf(body, limb), wanted.hingeOf(body, limb), 1e-3f),
                  as.name);

        auto heel = fit.placeOf(body, fit.heelOf(BodyLimb::LeftFoot)) / as.scale;
        check(near(heel,
                   wanted.placeOf(body, wanted.heelOf(BodyLimb::LeftFoot)),
                   1e-3f),
              as.name);
    }
};
