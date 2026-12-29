#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
const auto quarterTurnZ = Quat {0.f, 0.f, halfRoot, halfRoot};

bool nearWeights(const Vector<float>& values, const Vector<float>& expected)
{
    if (values.size() != expected.size())
        return false;

    for (int i = 0; i < values.size(); ++i)
    {
        if (!near(values[i], expected[i]))
            return false;
    }

    return true;
}

bool isUnit(const Quat& q)
{
    return near(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.f);
}

bool allFinite(const Vector<Mat4>& matrices)
{
    for (const auto& matrix: matrices)
    {
        for (auto value: matrix.values)
        {
            if (!std::isfinite(value))
                return false;
        }
    }

    return true;
}

AnimationSampler makeSampler(Interpolation interpolation,
                             Vector<float> times,
                             int components,
                             Vector<float> values)
{
    auto sampler = AnimationSampler {};
    sampler.interpolation = interpolation;
    sampler.times = std::move(times);
    sampler.components = components;
    sampler.values = std::move(values);
    return sampler;
}

AnimationSampler threeKeyTranslation(Interpolation interpolation)
{
    return makeSampler(
        interpolation, {0.f, 1.f, 2.f}, 3, {0, 0, 0, 10, 20, 30, 5, 5, 5});
}

Animation singleChannel(int nodeIndex, AnimationPath path, AnimationSampler sampler)
{
    auto animation = Animation {};
    animation.samplers.add(std::move(sampler));
    animation.channels.add(AnimationChannel {0, nodeIndex, path});
    return animation;
}

Model twoClipModel()
{
    auto model = Model {};
    model.nodes.add(Node {});
    model.animations.add(singleChannel(
        0,
        AnimationPath::Translation,
        makeSampler(Interpolation::Linear, {0.f, 2.f}, 3, {0, 0, 0, 2, 0, 0})));
    model.animations.add(singleChannel(
        0,
        AnimationPath::Translation,
        makeSampler(Interpolation::Linear, {0.f, 1.f}, 3, {10, 0, 0, 10, 0, 0})));
    return model;
}

Model skinnedModel()
{
    auto model = Model {};
    model.meshes.add(Mesh {});

    auto meshNode = Node {};
    meshNode.meshIndex = 0;
    meshNode.skinIndex = 0;
    meshNode.local.translation = {5.f, 0.f, 0.f};

    auto rootJoint = Node {};
    rootJoint.children = {2};

    auto tipJoint = Node {};
    tipJoint.parent = 1;
    tipJoint.local.translation = {0.f, 1.f, 0.f};

    model.nodes.add(meshNode);
    model.nodes.add(rootJoint);
    model.nodes.add(tipJoint);

    auto skin = Skin {};
    skin.joints = {1, 2};
    skin.inverseBindMatrices = {Mat4 {}, Mat4::translation({0.f, -1.f, 0.f})};
    model.skins.add(skin);
    return model;
}

Model morphModel()
{
    auto model = Model {};
    auto mesh = Mesh {};
    auto& primitive = mesh.primitives.emplace_back();
    primitive.morphTargets.resize(2);
    mesh.weights = {0.25f, 0.5f};
    model.meshes.add(mesh);

    auto withDefaults = Node {};
    withDefaults.meshIndex = 0;

    auto withOverride = Node {};
    withOverride.meshIndex = 0;
    withOverride.weights = {1.f, 0.f};

    model.nodes.add(withDefaults);
    model.nodes.add(withOverride);
    model.nodes.add(Node {});
    return model;
}
} // namespace

auto tStep = test("AnimationSampling/stepHoldsPreviousKey") = []
{
    auto sampler = threeKeyTranslation(Interpolation::Step);
    check(near(sampleVec3(sampler, 0.5f), {0, 0, 0}));
    check(near(sampleVec3(sampler, 1.f), {10, 20, 30}));
    check(near(sampleVec3(sampler, 1.99f), {10, 20, 30}));
    check(near(sampleVec3(sampler, 2.f), {5, 5, 5}));
};

auto tLinear = test("AnimationSampling/linearInterpolatesComponents") = []
{
    auto sampler = threeKeyTranslation(Interpolation::Linear);
    check(near(sampleVec3(sampler, 0.25f), {2.5f, 5.f, 7.5f}));
    check(near(sampleVec3(sampler, 1.f), {10, 20, 30}));
    check(near(sampleVec3(sampler, 1.5f), {7.5f, 12.5f, 17.5f}));
};

auto tClamp = test("AnimationSampling/clampsOutsideKeyframes") = []
{
    auto sampler = threeKeyTranslation(Interpolation::Linear);
    check(near(sampleVec3(sampler, -1.f), {0, 0, 0}));
    check(near(sampleVec3(sampler, 5.f), {5, 5, 5}));

    auto single = makeSampler(Interpolation::Linear, {1.f}, 3, {4, 5, 6});
    check(near(sampleVec3(single, 0.f), {4, 5, 6}));
    check(near(sampleVec3(single, 3.f), {4, 5, 6}));
};

auto tCubic = test("AnimationSampling/cubicSplineHermite") = []
{
    auto sampler =
        makeSampler(Interpolation::CubicSpline,
                    {0.f, 2.f},
                    3,
                    {0, 0, 0, 1, 7, 0, 2, 0, 0, -1, 0, 0, 3, 7, 0, 0, 0, 0});
    check(near(sampleVec3(sampler, 0.f), {1, 7, 0}));
    check(near(sampleVec3(sampler, 0.5f), {1.96875f, 7, 0}));
    check(near(sampleVec3(sampler, 1.f), {2.75f, 7, 0}));
    check(near(sampleVec3(sampler, 2.f), {3, 7, 0}));
};

auto tCubicRotation = test("AnimationSampling/cubicRotationIsNormalised") = []
{
    auto q = quarterTurnZ;
    auto sampler = makeSampler(
        Interpolation::CubicSpline, {0.f, 1.f}, 4, {0,   0,   0,   0,   0, 0, 0, 1,
                                                    0,   0,   0,   0,   0, 0, 0, 0,
                                                    q.x, q.y, q.z, q.w, 0, 0, 0, 0});
    auto rotation = sampleRotation(sampler, 0.5f);
    check(isUnit(rotation));
    check(near(rotation * Vec3 {1, 0, 0}, {halfRoot, halfRoot, 0}));
};

auto tShortestPath = test("AnimationSampling/slerpTakesShortestPath") = []
{
    auto q = quarterTurnZ;
    auto sampler = makeSampler(
        Interpolation::Linear, {0.f, 1.f}, 4, {0, 0, 0, 1, -q.x, -q.y, -q.z, -q.w});
    auto rotation = sampleRotation(sampler, 0.5f);
    check(isUnit(rotation));
    check(near(rotation * Vec3 {1, 0, 0}, {halfRoot, halfRoot, 0}));
    check(near(sampleRotation(sampler, 1.f) * Vec3 {1, 0, 0}, {0, 1, 0}));
};

auto tStepRotation = test("AnimationSampling/stepRotation") = []
{
    auto q = quarterTurnZ;
    auto sampler = makeSampler(
        Interpolation::Step, {0.f, 1.f}, 4, {0, 0, 0, 1, q.x, q.y, q.z, q.w});
    check(near(sampleRotation(sampler, 0.9f) * Vec3 {1, 0, 0}, {1, 0, 0}));
    check(near(sampleRotation(sampler, 1.f) * Vec3 {1, 0, 0}, {0, 1, 0}));
};

auto tDuration = test("AnimationSampling/duration") = []
{
    auto animation = Animation {};
    animation.samplers.add(threeKeyTranslation(Interpolation::Linear));
    animation.samplers.add(makeSampler(Interpolation::Linear, {0.f, 3.5f}, 3, {}));
    check(near(animationDuration(animation), 3.5f));
    check(near(animationDuration(Animation {}), 0.f));
};

auto tRestPose = test("AnimationPose/startsAtRest") = []
{
    auto model = skinnedModel();
    auto pose = restPose(model);
    check(pose.locals.size() == 3);
    check(near(pose.locals[0].translation, {5, 0, 0}));
    check(near(pose.locals[2].translation, {0, 1, 0}));
};

auto tApply = test("AnimationPose/applyAnimationOverridesChannels") = []
{
    auto model = twoClipModel();
    auto pose = animatedPose(model, model.animations[0], 1.f);
    check(near(pose.locals[0].translation, {1, 0, 0}));
    check(near(pose.locals[0].scale, {1, 1, 1}));
};

auto tBlend = test("AnimationPose/crossfadeBlendsPoses") = []
{
    auto model = twoClipModel();
    auto pose = crossfadedPose(
        model, model.animations[0], 1.f, model.animations[1], 0.f, 0.25f);
    check(near(pose.locals[0].translation, {3.25f, 0, 0}));

    auto from = Pose {};
    from.locals.add(TRS {});
    from.weights.add(Vector<float> {0.f, 1.f});
    auto to = from;
    to.locals[0].rotation = quarterTurnZ;
    to.weights[0] = {1.f};

    auto blended = blendPoses(from, to, 0.5f);
    check(
        near(blended.locals[0].rotation * Vec3 {1, 0, 0}, {halfRoot, halfRoot, 0}));
    check(nearWeights(blended.weights[0], {0.5f, 0.5f}));
};

auto tHierarchy = test("AnimationHierarchy/worldMatrices") = []
{
    auto model = Model {};
    auto parent = Node {};
    parent.local.translation = {1, 0, 0};
    parent.local.rotation = quarterTurnZ;
    parent.children = {1};
    auto child = Node {};
    child.parent = 0;
    child.local.translation = {1, 0, 0};
    child.local.scale = {2, 2, 2};
    model.nodes.add(parent);
    model.nodes.add(child);

    auto rest = worldMatrices(model);
    check(rest.size() == 2);
    check(near(transformPoint(rest[0], {0, 0, 0}), {1, 0, 0}));
    check(near(transformPoint(rest[1], {1, 0, 0}), {1, 3, 0}));

    auto pose = restPose(model);
    pose.locals[0].rotation = {};
    auto animated = worldMatrices(model, pose);
    check(near(transformPoint(animated[1], {1, 0, 0}), {4, 0, 0}));
};

auto tPaletteWorld = test("AnimationSkin/paletteInWorldSpace") = []
{
    auto model = skinnedModel();
    auto pose = restPose(model);
    auto restWorlds = worldMatrices(model, pose);
    auto atRest = jointMatrices(model, 0, restWorlds);
    check(atRest.size() == 2);
    check(near(transformPoint(atRest[1], {0, 2, 0}), {0, 2, 0}));

    pose.locals[2].rotation = quarterTurnZ;
    auto worlds = worldMatrices(model, pose);
    auto palette = jointMatrices(model, 0, worlds);
    check(near(transformPoint(palette[0], {0, 2, 0}), {0, 2, 0}));
    check(near(transformPoint(palette[1], {0, 2, 0}), {-1, 1, 0}));
};

auto tPaletteMesh = test("AnimationSkin/paletteRelativeToMeshNode") = []
{
    auto model = skinnedModel();
    auto pose = restPose(model);
    pose.locals[2].rotation = quarterTurnZ;
    auto worlds = worldMatrices(model, pose);
    auto palette = jointMatrices(model, 0, worlds, 0);
    check(near(transformPoint(palette[1], {0, 2, 0}), {-6, 1, 0}));
    check(near(transformPoint(worlds[0] * palette[1], {0, 2, 0}), {-1, 1, 0}));
    check(jointMatrices(model, 3, worlds).empty());
};

auto tSkeletonSegments = test("AnimationSkin/skeletonSegmentsFollowJoints") = []
{
    auto model = skinnedModel();
    auto pose = restPose(model);
    pose.locals[1].translation = {0.f, 0.f, 2.f};
    auto worlds = worldMatrices(model, pose);

    auto joints = jointPositions(model, worlds);
    check(joints.size() == 2);
    check(near(joints[0], {0, 0, 2}) && near(joints[1], {0, 1, 2}));

    auto bones = boneSegments(model, worlds);
    check(bones.size() == 1);
    check(near(bones[0].head, {0, 0, 2}) && near(bones[0].tail, {0, 1, 2}));
};

auto tPosedBounds = test("AnimationSkin/posedBoundsSkinsVertices") = []
{
    auto model = skinnedModel();
    auto& primitive = model.meshes[0].primitives.emplace_back();

    auto base = Vertex {};
    base.joints = Array<std::uint16_t, 4> {0, 0, 0, 0};
    base.weights = {1.f, 0.f, 0.f, 0.f};
    primitive.vertices.add(base);

    auto tip = Vertex {};
    tip.position = {0.f, 2.f, 0.f};
    tip.joints = Array<std::uint16_t, 4> {1, 0, 0, 0};
    tip.weights = {1.f, 0.f, 0.f, 0.f};
    primitive.vertices.add(tip);

    auto rest = posedBounds(model, restPose(model));
    check(near(rest.minimum, {0, 0, 0}) && near(rest.maximum, {0, 2, 0}));

    auto pose = restPose(model);
    pose.locals[2].rotation = quarterTurnZ;
    auto bent = posedBounds(model, pose);
    check(near(bent.minimum, {-1, 0, 0}) && near(bent.maximum, {0, 1, 0}));
};

auto tMorphDefaults = test("AnimationMorph/weightsFromMeshAndNode") = []
{
    auto model = morphModel();
    auto pose = restPose(model);
    check(nearWeights(morphWeights(model, pose, 0), {0.25f, 0.5f}));
    check(nearWeights(morphWeights(model, pose, 1), {1.f, 0.f}));
    check(morphWeights(model, pose, 2).empty());
    check(morphTargetCount(model.meshes[0]) == 2);

    pose.weights[0] = {0.75f};
    check(nearWeights(morphWeights(model, pose, 0), {0.75f, 0.f}));
};

auto tMorphChannel = test("AnimationMorph/weightChannel") = []
{
    auto model = morphModel();
    auto animation = singleChannel(
        0,
        AnimationPath::Weights,
        makeSampler(Interpolation::Linear, {0.f, 1.f}, 2, {0, 0, 1, 0.5f}));
    auto pose = animatedPose(model, animation, 0.5f);
    check(nearWeights(morphWeights(model, pose, 0), {0.5f, 0.25f}));
    check(nearWeights(morphWeights(model, pose, 1), {1.f, 0.f}));
};

auto tPlayerLoops = test("AnimationPlayer/loops") = []
{
    auto model = twoClipModel();
    auto player = AnimationPlayer(model);
    check(player.getClip() == 0);
    check(!player.isPlaying());
    check(near(player.getClipDuration(0), 2.f));

    player.update(1.f);
    check(near(player.getTime(), 0.f));

    player.play(0);
    player.update(2.5f);
    check(near(player.getTime(), 0.5f));
    check(near(player.evaluate(model).locals[0].translation, {0.5f, 0, 0}));
};

auto tPlayerClamps = test("AnimationPlayer/clampsWithoutLooping") = []
{
    auto model = twoClipModel();
    auto player = AnimationPlayer(model);
    player.setLooping(false);
    player.play(0);
    player.update(2.5f);
    check(near(player.getTime(), 2.f));
    check(near(player.evaluate(model).locals[0].translation, {2, 0, 0}));
};

auto tPlayerReverse = test("AnimationPlayer/reverseSpeedWraps") = []
{
    auto model = twoClipModel();
    auto player = AnimationPlayer(model);
    player.play(0);
    player.setSpeed(-1.f);
    player.update(0.5f);
    check(near(player.getTime(), 1.5f));

    player.setSpeed(2.f);
    player.update(0.5f);
    check(near(player.getTime(), 0.5f));
};

auto tPlayerPause = test("AnimationPlayer/pauseStopsTime") = []
{
    auto model = twoClipModel();
    auto player = AnimationPlayer(model);
    player.play(0);
    player.update(0.5f);
    player.pause();
    player.update(1.f);
    check(near(player.getTime(), 0.5f));
    player.resume();
    player.update(1.f);
    check(near(player.getTime(), 1.5f));
};

auto tPlayerCrossfade = test("AnimationPlayer/crossfade") = []
{
    auto model = twoClipModel();
    auto player = AnimationPlayer(model);
    player.play(0);
    player.update(1.f);
    player.crossfadeTo(1, 1.f);
    check(player.isCrossfading());
    check(player.getClip() == 1);

    player.update(0.25f);
    check(near(player.getCrossfadeAmount(), 0.25f));
    check(near(player.evaluate(model).locals[0].translation, {3.4375f, 0, 0}));

    player.update(1.f);
    check(!player.isCrossfading());
    check(near(player.evaluate(model).locals[0].translation, {10, 0, 0}));
};

auto tPlayerEmpty = test("AnimationPlayer/noClipsGivesRestPose") = []
{
    auto model = skinnedModel();
    auto player = AnimationPlayer(model);
    check(player.getClip() == -1);
    player.update(1.f);
    check(near(player.evaluate(model).locals[0].translation, {5, 0, 0}));
};

auto tImportAnimation = test("GltfImporter/animationClips") = []
{
    auto json = std::string(R"({
        "asset":{"version":"2.0"},
        "scenes":[{"nodes":[0]}],
        "nodes":[{"name":"mover"}],
        "buffers":[{"byteLength":56,"uri":"data:application/octet-stream;base64,)");
    json +=
        "AAAAAAAAgD8AAAAAAAAAAAAAAAAAAABAAACAQAAAwEAAAIA/AACAPwAAgD8AAEBAAABAQAAAQEA=";
    json += R"("}],
        "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},
                       {"buffer":0,"byteOffset":8,"byteLength":24},
                       {"buffer":0,"byteOffset":32,"byteLength":24}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR",
             "min":[0],"max":[1]},
            {"bufferView":1,"componentType":5126,"count":2,"type":"VEC3"},
            {"bufferView":2,"componentType":5126,"count":2,"type":"VEC3"}],
        "animations":[{"name":"Move",
            "samplers":[{"input":0,"output":1},
                        {"input":0,"output":2,"interpolation":"STEP"}],
            "channels":[{"sampler":0,"target":{"node":0,"path":"translation"}},
                        {"sampler":1,"target":{"node":0,"path":"scale"}}]}]})";

    auto result = importGltf(asBytes(json));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.warnings.empty());
    check(model.animations.size() == 1);
    if (model.animations.size() != 1)
        return;

    const auto& animation = model.animations[0];
    check(animation.name == "Move");
    check(animation.channels.size() == 2);
    check(animation.samplers.size() == 2);
    check(animation.samplers[1].interpolation == Interpolation::Step);
    check(near(animationDuration(animation), 1.f));

    auto pose = animatedPose(model, animation, 0.5f);
    check(near(pose.locals[0].translation, {1, 2, 3}));
    check(near(pose.locals[0].scale, {1, 1, 1}));
};

namespace
{
constexpr auto curveStep = 1.0 / 64.0;

TimeCurve slowMotionLoop()
{
    return {90.0, {{20.0, 30.0, 0.25}, {50.0, 54.0, 0.0}, {70.0, 72.0, 2.0}}, 1.0};
}

bool staysSmooth(const TimeCurve& curve, double highestRate, double steepestRate)
{
    auto steps = static_cast<int>(curve.loopLength() / curveStep);
    auto smooth = true;

    for (int i = 0; i < steps; ++i)
    {
        auto from = i * curveStep;
        auto to = from + curveStep * 0.999;
        auto gained = curve.actionTimeAt(to) - curve.actionTimeAt(from);
        auto rateChange = std::abs(curve.rateAt(to) - curve.rateAt(from));
        auto average = (curve.rateAt(to) + curve.rateAt(from)) * 0.5f;

        smooth = smooth && gained >= 0.f && gained <= highestRate * curveStep + 1e-4
                 && rateChange <= steepestRate * curveStep + 1e-4
                 && near(gained, average * static_cast<float>(to - from), 2e-4f);
    }

    return smooth;
}
} // namespace

auto tCurvePlain = test("AnimationTimeCurve/withoutSectionsIsWallTime") = []
{
    auto curve = TimeCurve {90.0, {}, 0.5};
    check(curve.loopLength() == 90.f);
    check(curve.actionLength() == 90.f);
    check(curve.actionTimeAt(0.0) == 0.f);
    check(near(curve.actionTimeAt(37.5), 37.5f));
    check(curve.rateAt(37.5) == 1.f);
};

auto tCurveLength =
    test("AnimationTimeCurve/sectionsIntegrateToRateTimesLength") = []
{
    auto curve = slowMotionLoop();
    check(curve.loopLength() == 90.f);
    check(near(curve.actionLength(), 74.f + 2.5f + 0.f + 4.f, 1e-4f));

    check(curve.rateAt(10.0) == 1.f);
    check(curve.rateAt(25.0) == 0.25f);
    check(near(curve.rateAt(20.0), 0.625f));
    check(curve.rateAt(52.0) == 0.f);
    check(curve.rateAt(71.0) == 2.f);

    check(near(curve.actionTimeAt(19.0), 19.f, 1e-4f));
    check(near(curve.actionTimeAt(25.0), 21.25f, 1e-4f));
    check(near(curve.actionTimeAt(31.0) - curve.actionTimeAt(19.0), 4.5f, 1e-4f));
    check(curve.actionTimeAt(51.0) == curve.actionTimeAt(53.0));
};

auto tCurveWraps = test("AnimationTimeCurve/wallTimeWraps") = []
{
    auto curve = slowMotionLoop();

    for (auto time: {0.0, 20.25, 29.75, 52.0, 89.5})
    {
        for (auto loops: {-1e6, -1.0, 1.0, 1e6})
        {
            auto wrapped = time + loops * 90.0;
            check(
                near(curve.actionTimeAt(wrapped), curve.actionTimeAt(time), 1e-4f));
            check(near(curve.rateAt(wrapped), curve.rateAt(time), 1e-4f));
        }
    }

    check(curve.actionTimeAt(90.0) == 0.f);
    check(curve.actionTimeAt(-1e-20) == 0.f);
};

auto tCurveSmooth = test("AnimationTimeCurve/monotonicAndContinuous") = []
{ check(staysSmooth(slowMotionLoop(), 2.0, 1.5)); };

auto tCurveSeam = test("AnimationTimeCurve/seamKeepsRate") = []
{
    auto wrapping = TimeCurve {90.0, {{88.0, 93.0, 0.5}}, 1.0};
    auto meeting = TimeCurve {90.0, {{0.0, 5.0, 0.2}, {80.0, 90.0, 2.0}}, 1.0};

    check(near(wrapping.actionLength(), 87.5f, 1e-4f));
    check(wrapping.rateAt(0.0) == 0.5f);
    check(near(meeting.actionLength(), 96.f, 1e-4f));
    check(near(meeting.rateAt(0.0), 1.1f));

    for (const auto& curve: {slowMotionLoop(), wrapping, meeting})
    {
        check(curve.actionTimeAt(0.0) == 0.f);
        check(near(curve.actionTimeAt(90.0 - 1e-6), curve.actionLength(), 1e-4f));
        check(near(curve.rateAt(90.0 - 1e-6), curve.rateAt(0.0), 1e-4f));
        check(staysSmooth(curve, 2.0, 2.7));
    }
};

auto tCurveSections =
    test("AnimationTimeCurve/touchingOverlappingAndShortSections") = []
{
    auto touching = TimeCurve {20.0, {{4.0, 6.0, 0.5}, {6.0, 8.0, 0.5}}, 0.5};
    check(touching.rateAt(6.0) == 0.5f);
    check(near(touching.actionLength(), 18.f));

    auto overlapping = TimeCurve {20.0, {{4.0, 10.0, 0.5}, {6.0, 8.0, 0.0}}, 0.5};
    check(overlapping.rateAt(5.0) == 0.5f);
    check(overlapping.rateAt(7.0) == 0.f);
    check(near(overlapping.actionLength(), 16.f));

    auto shorter = TimeCurve {20.0, {{5.0, 5.5, 0.0}}, 4.0};
    check(near(shorter.rateAt(5.25), 0.f));
    check(near(shorter.actionLength(), 19.5f));
    check(staysSmooth(shorter, 1.0, 3.1));

    auto wholeLoop = TimeCurve {20.0, {{0.0, 20.0, 0.5}}, 1.0};
    check(wholeLoop.rateAt(0.0) == 0.5f);
    check(near(wholeLoop.actionLength(), 10.f));

    auto backwards = TimeCurve {20.0, {{8.0, 4.0, 0.0}}, 1.0};
    check(backwards.actionLength() == 20.f);

    auto sudden = TimeCurve {20.0, {{5.0, 10.0, 0.0}}, 0.0};
    check(sudden.rateAt(4.99) == 1.f);
    check(sudden.rateAt(5.0) == 0.f);
    check(near(sudden.actionTimeAt(12.0), 7.f));

    auto empty = TimeCurve {0.0, {{0.0, 1.0, 0.5}}, 1.0};
    check(empty.actionTimeAt(3.0) == 0.f);
    check(empty.actionLength() == 0.f);
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
namespace
{
std::optional<Model> loadAnimatedSample(const char* file)
{
    auto result = importGltf(FilePath(EACP_MODELS_SAMPLE_DIRECTORY) / file);
    check(result.model.has_value(), result.error);
    return std::move(result.model);
}

int firstSkinnedNode(const Model& model)
{
    for (int i = 0; i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].skinIndex >= 0)
            return i;
    }

    return -1;
}

bool paletteFinite(const Model& model, const Pose& pose)
{
    auto worlds = worldMatrices(model, pose);
    auto node = firstSkinnedNode(model);
    auto skin = model.nodes[node].skinIndex;
    auto palette = jointMatrices(model, skin, worlds, node);
    return palette.size() == model.skins[skin].joints.size() && allFinite(palette);
}
} // namespace

auto tSimpleSkin = test("KhronosAnimation/SimpleSkin") = []
{
    auto model = loadAnimatedSample("SimpleSkin.gltf");
    if (!model)
        return;

    check(model->animations.size() == 1);
    check(model->skins.size() == 1);
    if (model->animations.empty() || model->skins.empty())
        return;

    check(near(animationDuration(model->animations[0]), 5.5f));

    auto pose = animatedPose(*model, model->animations[0], 1.f);
    auto worlds = worldMatrices(*model, pose);
    auto palette = jointMatrices(*model, 0, worlds, 0);
    check(palette.size() == 2);
    if (palette.size() == 2)
    {
        check(near(transformPoint(palette[1], {0, 2, 0}), {-1, 1, 0}, 1e-4f));
        check(near(transformPoint(palette[0], {0, 2, 0}), {0, 2, 0}));
    }
};

auto tRiggedSimple = test("KhronosAnimation/RiggedSimple") = []
{
    auto model = loadAnimatedSample("RiggedSimple.glb");
    if (!model || model->animations.empty())
        return;

    check(near(animationDuration(model->animations[0]), 2.083333f, 1e-4f));
    for (auto time: {0.f, 0.7f, 1.3f, 2.5f})
        check(
            paletteFinite(*model, animatedPose(*model, model->animations[0], time)));
};

auto tMorphCube = test("KhronosAnimation/AnimatedMorphCube") = []
{
    auto model = loadAnimatedSample("AnimatedMorphCube.glb");
    if (!model || model->animations.empty())
        return;

    check(model->animations[0].channels.size() == 1);
    check(model->animations[0].samplers[0].components == 2);
    check(nearWeights(morphWeights(*model, restPose(*model), 0), {0.f, 0.f}));

    for (auto time: {0.f, 1.f, 2.5f, 4.f})
    {
        auto weights = morphWeights(
            *model, animatedPose(*model, model->animations[0], time), 0);
        check(weights.size() == 2);
        for (auto weight: weights)
            check(weight >= -1e-5f && weight <= 1.f + 1e-5f);
    }
};

auto tCesiumMan = test("KhronosAnimation/CesiumMan") = []
{
    auto model = loadAnimatedSample("CesiumMan.glb");
    if (!model || model->animations.empty())
        return;

    check(model->skins.size() == 1 && model->skins[0].joints.size() == 19);
    check(near(animationDuration(model->animations[0]), 2.f, 1e-4f));
    for (auto time: {0.f, 0.5f, 1.f, 1.9f})
        check(
            paletteFinite(*model, animatedPose(*model, model->animations[0], time)));
};

auto tFox = test("KhronosAnimation/Fox") = []
{
    auto model = loadAnimatedSample("Fox.glb");
    if (!model)
        return;

    check(model->animations.size() == 3);
    if (model->animations.size() != 3)
        return;

    check(model->animations[0].name == "Survey");
    check(model->animations[1].name == "Walk");
    check(model->animations[2].name == "Run");
    check(model->skins.size() == 1 && model->skins[0].joints.size() == 24);

    auto player = AnimationPlayer(*model);
    player.play(1);
    player.update(0.3f);
    check(paletteFinite(*model, player.evaluate(*model)));
    player.crossfadeTo(2, 0.5f);
    player.update(0.2f);
    check(player.isCrossfading());
    check(paletteFinite(*model, player.evaluate(*model)));
    player.update(0.5f);
    check(!player.isCrossfading());
    check(player.getClip() == 2);
    check(paletteFinite(*model, player.evaluate(*model)));
};
#endif
