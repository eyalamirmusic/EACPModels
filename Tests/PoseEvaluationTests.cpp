#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
const auto quarterTurnX = Quat {halfRoot, 0.f, 0.f, halfRoot};
const auto quarterTurnY = Quat {0.f, halfRoot, 0.f, halfRoot};
const auto eighthTurnSine = std::sin(0.25f * 3.14159265f);

constexpr auto bodyNode = 0;
constexpr auto neckNode = 1;
constexpr auto headNode = 2;
constexpr auto skinnedNode = 3;

Vec3 originOf(const Mat4& matrix)
{
    return transformPoint(matrix, Vec3 {});
}

AnimationSampler linearSampler(int components, Vector<float> values)
{
    auto sampler = AnimationSampler {};
    sampler.interpolation = Interpolation::Linear;
    sampler.times = {0.f, 1.f};
    sampler.components = components;
    sampler.values = std::move(values);
    return sampler;
}

Animation oneChannelClip(const std::string& name,
                         int nodeIndex,
                         AnimationPath path,
                         AnimationSampler sampler)
{
    auto clip = Animation {};
    clip.name = name;
    clip.samplers.add(std::move(sampler));
    clip.channels.add(AnimationChannel {0, nodeIndex, path});
    return clip;
}

Mesh unitBoxCorners()
{
    auto mesh = Mesh {};
    auto& primitive = mesh.primitives.emplace_back();

    for (auto x: {-0.5f, 0.5f})
    {
        for (auto y: {-0.5f, 0.5f})
        {
            for (auto z: {-0.5f, 0.5f})
            {
                auto vertex = Vertex {};
                vertex.position = {x, y, z};
                primitive.vertices.add(vertex);
            }
        }
    }

    return mesh;
}

Mesh skinnedToFirstJoint()
{
    auto mesh = unitBoxCorners();

    for (auto& vertex: mesh.primitives[0].vertices)
        vertex.weights = {1.f, 0.f, 0.f, 0.f};

    mesh.primitives[0].morphTargets.resize(1);
    mesh.primitives[0].morphTargets[0].positions.resize(8);
    return mesh;
}

Node namedNode(const std::string& name, int parent, const Vec3& translation)
{
    auto node = Node {};
    node.name = name;
    node.parent = parent;
    node.local.translation = translation;
    return node;
}

// A character built the way a game builds one from parts: a body on the root,
// a neck bone, a head parented to the neck bone, and a skinned mesh bound to
// the neck. "Nod" turns the neck a quarter turn about x over a second, "Walk"
// moves the body 4 along x.
Model partsOnBones()
{
    auto model = Model {};
    model.meshes.add(unitBoxCorners());
    model.meshes.add(skinnedToFirstJoint());

    auto body = namedNode("Body", -1, {0.f, 1.f, 0.f});
    body.meshIndex = 0;
    body.children = {neckNode, skinnedNode};

    auto neck = namedNode("Neck", bodyNode, {0.f, 0.f, 1.f});
    neck.children = {headNode};

    auto head = namedNode("Head", neckNode, {0.f, 0.f, 0.5f});
    head.meshIndex = 0;

    auto skinned = namedNode("Skinned", bodyNode, {2.f, 0.f, 0.f});
    skinned.meshIndex = 1;
    skinned.skinIndex = 0;

    model.nodes = {body, neck, head, skinned};

    auto skin = Skin {};
    skin.joints = {neckNode};
    skin.inverseBindMatrices = {Mat4::translation({0.f, -1.f, -1.f})};
    model.skins.add(skin);

    auto scene = Scene {};
    scene.roots = {bodyNode};
    model.scenes.add(scene);
    model.defaultScene = 0;

    auto noRotationToQuarterTurnX = Vector<float> {0.f,
                                                   0.f,
                                                   0.f,
                                                   1.f,
                                                   quarterTurnX.x,
                                                   quarterTurnX.y,
                                                   quarterTurnX.z,
                                                   quarterTurnX.w};
    model.animations.add(oneChannelClip("Nod",
                                        neckNode,
                                        AnimationPath::Rotation,
                                        linearSampler(4, noRotationToQuarterTurnX)));
    model.animations.add(oneChannelClip("Walk",
                                        bodyNode,
                                        AnimationPath::Translation,
                                        linearSampler(3, {0, 1, 0, 4, 1, 0})));
    return model;
}

TRS facingWorldForwards(const TRS& animatedLocal, const Mat4& parentWorld)
{
    auto local = animatedLocal;
    local.rotation = parentWorld.decompose().rotation.inverse();
    return local;
}
} // namespace

auto tParts = test("PoseEvaluation/meshPartsNameTheirBones") = []
{
    auto model = partsOnBones();
    auto parts = meshParts(model);
    check(parts.size() == 3);

    auto rigid = rigidParts(model);
    check(rigid.size() == 2);
    if (rigid.size() != 2)
        return;

    check(rigid[0].nodeIndex == bodyNode && rigid[0].meshIndex == 0);
    check(rigid[0].parentNodeIndex == -1 && rigid[0].boneNodeIndex == -1);

    check(rigid[1].nodeIndex == headNode);
    check(rigid[1].parentNodeIndex == neckNode
          && rigid[1].boneNodeIndex == neckNode);

    auto evaluator = PoseEvaluator {model};
    check(evaluator.getMeshParts().size() == 3);
    check(evaluator.getRigidParts().size() == 2);

    for (const auto& part: parts)
    {
        if (part.nodeIndex == skinnedNode)
            check(part.isSkinned() && part.skinIndex == 0);
    }

    check(findAnimation(model, "Walk") == 1);
    check(findAnimation(model, "Run") == -1);
};

auto tClipTimes = test("PoseEvaluation/clipMatricesAtKnownTimes") = []
{
    auto model = partsOnBones();
    auto evaluator = PoseEvaluator {model};
    auto nod = findAnimation(model, "Nod");

    const auto& rest = evaluator.evaluateClip(nod, 0.f);
    check(rest.getNodeCount() == 4);
    check(near(originOf(rest.worldMatrixOf(headNode)), {0.f, 1.f, 1.5f}));

    const auto& halfway = evaluator.evaluateClip(nod, 0.5f);
    check(near(originOf(halfway.worldMatrixOf(headNode)),
               {0.f, 1.f - 0.5f * eighthTurnSine, 1.f + 0.5f * eighthTurnSine}));

    const auto& nodded = evaluator.evaluateClip(nod, 1.f);
    check(near(originOf(nodded.worldMatrixOf(headNode)), {0.f, 0.5f, 1.f}));
    check(near(originOf(nodded.matrixRelativeTo(headNode, bodyNode)),
               {0.f, -0.5f, 1.f}));

    auto placement = Mat4::translation({10.f, 0.f, 0.f});
    check(near(originOf(nodded.worldMatrixOf(headNode, placement)),
               {10.f, 0.5f, 1.f}));

    auto headNormals = nodded.normalMatrixOf(headNode);
    check(near(transformDirection(headNormals, {0.f, 0.f, 1.f}), {0.f, -1.f, 0.f}));

    check(near(originOf(nodded.worldMatrixOf(99)), {}));
    check(evaluator.getEvaluatedPose().getNodeCount() == 4);
};

auto tNormals = test("PoseEvaluation/normalMatricesAreInverseTranspose") = []
{
    auto model = partsOnBones();
    auto rest = evaluatePose(model, restPose(model));
    auto stretched = Mat4::scale({2.f, 1.f, 1.f});
    auto normals = rest.normalMatrixOf(bodyNode, stretched);

    check(near(normalize(transformDirection(normals, {1.f, 0.f, 0.f})),
               {1.f, 0.f, 0.f}));
    check(near(normalize(transformDirection(normals, {1.f, 1.f, 0.f})),
               normalize(Vec3 {1.f, 2.f, 0.f})));

    check(normalMatrixFor(Mat4::scale(0.f)) == Mat4 {});
    check(isMirroring(Mat4::scale({-1.f, 1.f, 1.f})));
    check(!isMirroring(stretched));
};

auto tCrossfade = test("PoseEvaluation/crossfadesBlendBothClips") = []
{
    auto model = partsOnBones();
    auto evaluator = PoseEvaluator {model};
    auto nod = findAnimation(model, "Nod");
    auto walk = findAnimation(model, "Walk");

    const auto& blended = evaluator.evaluateCrossfade(nod, 1.f, walk, 1.f, 0.5f);
    check(near(originOf(blended.worldMatrixOf(bodyNode)), {2.f, 1.f, 0.f}));
    check(near(originOf(blended.worldMatrixOf(headNode)),
               {2.f, 1.f - 0.5f * eighthTurnSine, 1.f + 0.5f * eighthTurnSine}));

    auto player = AnimationPlayer {model};
    player.play(nod);
    player.update(0.5f);
    player.crossfadeTo(walk, 1.f);
    player.update(0.25f);
    check(player.isCrossfading());

    auto fromPlayer = evaluator.evaluate(player);
    auto expected = evaluator.evaluateCrossfade(nod, 0.75f, walk, 0.25f, 0.25f);
    for (int i = 0; i < model.nodes.size(); ++i)
        check(nearlyEqual(fromPlayer.worldMatrixOf(i), expected.worldMatrixOf(i)));
};

auto tOverride = test("PoseEvaluation/overridesComposeBeforeChildren") = []
{
    auto model = partsOnBones();
    auto evaluator = PoseEvaluator {model};
    auto pose = restPose(model);
    pose.locals[bodyNode].rotation = quarterTurnY;

    const auto& turned = evaluator.evaluate(pose);
    check(near(transformDirection(turned.worldMatrixOf(headNode), {0, 0, 1}),
               {1.f, 0.f, 0.f}));

    check(evaluator.setOverride("Neck", facingWorldForwards));
    check(evaluator.hasOverride(neckNode));
    check(!evaluator.setOverride("Tail", facingWorldForwards));

    const auto& facing = evaluator.evaluate(pose);
    check(near(transformDirection(facing.worldMatrixOf(headNode), {0, 0, 1}),
               {0.f, 0.f, 1.f}));
    check(near(transformDirection(facing.worldMatrixOf(neckNode), {1, 0, 0}),
               {1.f, 0.f, 0.f}));
    check(near(originOf(facing.worldMatrixOf(neckNode)), {1.f, 1.f, 0.f}),
          "the neck keeps its place on the turned body; only its turn is replaced");
    check(near(originOf(facing.worldMatrixOf(headNode)), {1.f, 1.f, 0.5f}));
    check(near(facing.locals[neckNode].rotation * Vec3 {1.f, 0.f, 0.f},
               {0.f, 0.f, 1.f}),
          "the local the override returned is kept");
    check(near(pose.locals[neckNode].rotation.w, 1.f),
          "the input pose is untouched");

    evaluator.setOverride(neckNode,
                          [](const TRS& local, const Mat4&)
                          {
                              auto moved = local;
                              moved.translation.y += 1.f;
                              return moved;
                          });
    const auto& raised = evaluator.evaluate(pose);
    check(near(originOf(raised.worldMatrixOf(headNode)), {1.5f, 2.f, 0.f}));

    evaluator.clearOverride(neckNode);
    check(!evaluator.hasOverride(neckNode));
    const auto& cleared = evaluator.evaluate(pose);
    check(near(originOf(cleared.worldMatrixOf(headNode)), {1.5f, 1.f, 0.f}));

    auto ignored = Vector<NodeOverride> {};
    ignored.add(NodeOverride {42});
    auto unaffected = evaluatePose(model, pose, ignored);
    check(unaffected.worldMatrices == worldMatrices(model, pose));
};

auto tOverrideBounds = test("PoseEvaluation/boundsFollowOverrides") = []
{
    auto model = partsOnBones();
    auto evaluator = PoseEvaluator {model};
    evaluator.evaluateRest();
    check(evaluator.getPosedBounds() == posedBounds(model, restPose(model)));

    evaluator.setOverride(bodyNode,
                          [](const TRS& local, const Mat4&)
                          {
                              auto moved = local;
                              moved.translation.x += 100.f;
                              return moved;
                          });
    evaluator.evaluateRest();
    check(evaluator.getPosedBounds().minimum.x > 99.f);
    check(posedBounds(model, EvaluatedPose {}).empty());
};

auto tSkinPalette = test("PoseEvaluation/skinPalettesAreRelativeToTheMeshNode") = []
{
    auto model = partsOnBones();
    auto evaluator = PoseEvaluator {model};
    const auto& nodded = evaluator.evaluateClip(findAnimation(model, "Nod"), 1.f);

    auto palette = nodded.skinPaletteOf(skinnedNode);
    check(palette.size() == 1);
    check(nodded.skinPaletteOf(headNode).empty());
    check(nodded.morphWeightsOf(skinnedNode).size() == 1);
    check(nodded.morphWeightsOf(neckNode).empty());
    if (palette.size() != 1)
        return;

    auto inWorld = nodded.worldMatrixOf(skinnedNode) * palette[0];
    auto expected =
        nodded.worldMatrixOf(neckNode) * model.skins[0].inverseBindMatrices[0];
    check(nearlyEqual(inWorld, expected));
};

// What the renderer's PoseDeformation computed before it was built on
// evaluatePose, bit for bit, so what it draws is unchanged.
auto tMatchesRenderer = test("PoseEvaluation/matchesTheRenderersPerNodeMaths") = []
{
    for (const auto& model: {partsOnBones(), makeSkinnedStrip()})
    {
        for (int clip = 0; clip < model.animations.size(); ++clip)
        {
            auto pose = clipPose(model, clip, 0.37f);
            auto evaluated = evaluatePose(model, pose);
            auto worlds = worldMatrices(model, pose);
            check(evaluated.worldMatrices == worlds);
            check(evaluated.locals.size() == model.nodes.size());

            for (int i = 0; i < model.nodes.size(); ++i)
            {
                const auto& node = model.nodes[i];
                auto expectedPalette =
                    node.meshIndex >= 0
                        ? jointMatrices(model, node.skinIndex, worlds, i)
                        : Vector<Mat4> {};
                check(evaluated.skinPalettes[i] == expectedPalette);
                check(evaluated.morphWeights[i] == morphWeights(model, pose, i));
            }

            check(posedBounds(model, evaluated) == posedBounds(model, pose));
        }
    }
};

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
// The Blender-made rig (Tools/blender/make_two_bone_rig.py): "Bend" folds the
// upper bone 70 degrees against the lower one at its middle and back.
auto tTwoBoneRig = test("PoseEvaluation/twoBoneRigBendsAtTheMiddle") = []
{
    auto result =
        importGltf(FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / "TwoBoneRig.glb");
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    auto evaluator = PoseEvaluator {model};
    auto bend = findAnimation(model, "Bend");
    auto lower = findNode(model, "Lower");
    auto upper = findNode(model, "Upper");
    check(bend >= 0 && lower >= 0 && upper >= 0);
    if (bend < 0 || lower < 0 || upper < 0)
        return;

    check(evaluator.getMeshParts().size() == 1);
    check(evaluator.getRigidParts().empty());

    auto skinnedMesh = evaluator.getMeshParts()[0].nodeIndex;
    auto duration = animationDuration(model.animations[bend]);

    auto foldAngleDegrees = [&](const EvaluatedPose& pose)
    {
        auto joint = originOf(pose.worldMatrixOf(upper));
        auto tip = transformPoint(pose.worldMatrixOf(upper), {0.f, 1.f, 0.f});
        auto lowerDirection = normalize(joint - originOf(pose.worldMatrixOf(lower)));
        auto upperDirection = normalize(tip - joint);
        auto cosine = lowerDirection.x * upperDirection.x
                      + lowerDirection.y * upperDirection.y
                      + lowerDirection.z * upperDirection.z;
        return std::acos(std::clamp(cosine, -1.f, 1.f)) * 180.f / 3.14159265f;
    };

    const auto& start = evaluator.evaluateClip(bend, 0.f);
    check(near(originOf(start.worldMatrixOf(upper)), {0.f, 1.f, 0.f}, 1e-4f));
    check(foldAngleDegrees(start) < 0.1f);
    check(start.skinPaletteOf(skinnedMesh).size() == 2);

    const auto& middle = evaluator.evaluateClip(bend, duration * 0.5f);
    auto fold = foldAngleDegrees(middle);
    check(near(fold, 70.f, 0.5f), std::to_string(fold));
    check(near(length(originOf(middle.worldMatrixOf(upper))
                      - originOf(middle.worldMatrixOf(lower))),
               1.f,
               1e-4f),
          "the lower bone keeps its length");
    check(!near(originOf(middle.worldMatrixOf(upper)), {0.f, 1.f, 0.f}, 1e-3f),
          "the lower bone tilts");

    const auto& end = evaluator.evaluateClip(bend, duration);
    check(foldAngleDegrees(end) < 0.1f);
};
#endif
