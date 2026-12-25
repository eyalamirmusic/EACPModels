#include "GoldenImages.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <cmath>
#include <optional>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace RenderTestHelpers;
using eacp::GPU::Device;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::countPixels;
using eacp::Testing::isNearColor;

namespace
{
constexpr auto instanceSpacing = 1.6f;

struct InstancedView final : GPUView
{
    InstancedView(const Model& model, const OrbitCamera& cameraToUse)
        : gpuModel(GpuModel::upload(model))
        , camera(cameraToUse)
    {
        options.sampleCount = 1;
        options.unlit = true;
        options.tonemapper = Tonemapper::Clamp;
        options.clearColor = {0.f, 0.f, 0.f, 1.f};
        setSampleCount(1);
    }

    void render(Frame& frame) override
    {
        auto deformation = ModelDeformation {};
        deformation.nodeWorldMatrices = nodeWorldMatrices;
        renderer.render(frame, gpuModel, camera, options, deformation);
    }

    Image renderAt(int size)
    {
        setBounds({0.f, 0.f, static_cast<float>(size), static_cast<float>(size)});
        return renderToImage(1.f);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
    Vector<Mat4> nodeWorldMatrices;
};

// A unit quad facing +z, drawn by one node at three instances along x, each
// scaled along x by its entry of xScales (a negative one mirrors it).
Model instancedQuads(const Array<float, 3>& xScales = {1.f, 1.f, 1.f})
{
    auto primitive = Primitive {};
    primitive.materialIndex = 0;
    for (auto corner: {Vec3 {-.5f, -.5f, 0.f},
                       Vec3 {.5f, -.5f, 0.f},
                       Vec3 {.5f, .5f, 0.f},
                       Vec3 {-.5f, .5f, 0.f}})
    {
        auto vertex = Vertex {};
        vertex.position = corner;
        vertex.normal = {0.f, 0.f, 1.f};
        primitive.vertices.add(vertex);
        primitive.bounds.include(corner);
    }
    primitive.indices.add({0u, 1u, 2u, 0u, 2u, 3u});

    auto model = Model {};
    auto& mesh = model.meshes.emplace_back();
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));
    model.materials.add(Material {});

    auto& node = model.nodes.emplace_back();
    node.meshIndex = 0;
    auto offsets = Array<float, 3> {-instanceSpacing, 0.f, instanceSpacing};
    for (int i = 0; i < 3; ++i)
        node.instances.add(TRS {{offsets[i], 0.f, 0.f}, {}, {xScales[i], 1.f, 1.f}});

    model.scenes.emplace_back().roots.add(0);
    model.defaultScene = 0;
    return model;
}

OrbitCamera instancesCamera()
{
    return frontCamera(6.f);
}

// The image pixel a world point lands on, rows counted from the top.
Color pixelAt(const Image& image, const OrbitCamera& camera, const Vec3& point)
{
    auto clip =
        camera.viewProjectionMatrix(1.f) * Vec4 {point.x, point.y, point.z, 1.f};
    auto x = (clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(image.width());
    auto y = (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(image.height());
    return image.at(static_cast<int>(x), static_cast<int>(y));
}

bool isNearWhite(const Color& pixel)
{
    return isNearColor(pixel, {1.f, 1.f, 1.f, 1.f}, 0.05f);
}

bool isNearBlack(const Color& pixel)
{
    return isNearColor(pixel, {0.f, 0.f, 0.f, 1.f}, 0.05f);
}

int checkInstancesAt(const Image& image, const OrbitCamera& camera, float y)
{
    auto lit = 0;
    for (auto x: {-instanceSpacing, 0.f, instanceSpacing})
    {
        auto pixel = pixelAt(image, camera, {x, y, 0.f});
        check(isNearWhite(pixel), "instance drawn");
        lit += isNearWhite(pixel) ? 1 : 0;
    }
    for (auto x: {-instanceSpacing / 2, instanceSpacing / 2})
        check(isNearBlack(pixelAt(image, camera, {x, y, 0.f})),
              "gap between instances");
    return lit;
}
} // namespace

auto tInstancesDrawn = test("Instancing/everyInstanceDrawn") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = instancedQuads();
    auto view = InstancedView {model, instancesCamera()};
    check(view.gpuModel.instances.size() == 1);
    check(view.gpuModel.instances[0].instanceBatches.size() == 1);
    check(view.gpuModel.instances[0].instanceCount() == 3);
    check(std::abs(view.gpuModel.bounds.minimum.x + instanceSpacing + .5f) < 1e-5f);
    check(std::abs(view.gpuModel.bounds.maximum.x - instanceSpacing - .5f) < 1e-5f);

    auto image = view.renderAt(imageSize);
    check(image.isValid());
    if (!image.isValid())
        return;

    check(checkInstancesAt(image, view.camera, 0.f) == 3);
    check(view.renderer.lastSceneDraws().draws == 1, "one instanced draw");
    check(view.renderer.lastSceneDraws().instances == 3);
};

// Mirrored instances wind the other way, so they go in a batch of their own
// drawn with the opposite front face; back faces are still culled, so a
// mirrored instance drawn with the wrong one would be missing.
auto tMirroredInstances = test("Instancing/mirroredInstancesKeepTheirFrontFace") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = instancedQuads({1.f, -1.f, -1.f});
    auto view = InstancedView {model, instancesCamera()};
    const auto& batches = view.gpuModel.instances[0].instanceBatches;
    check(batches.size() == 2);
    if (batches.size() != 2)
        return;

    check(!batches[0].mirrored && batches[0].count() == 1);
    check(batches[1].mirrored && batches[1].count() == 2);

    auto image = view.renderAt(imageSize);
    check(image.isValid());
    if (!image.isValid())
        return;

    check(checkInstancesAt(image, view.camera, 0.f) == 3);
    check(view.renderer.lastSceneDraws().draws == 2, "one draw per handedness");
    check(view.renderer.lastSceneDraws().instances == 3);

    // A mirrored node flips every batch: the mirrored instances come back to
    // the node's handedness and the others leave it.
    view.nodeWorldMatrices.add(Mat4::scale(Vec3 {-1.f, 1.f, 1.f}));
    auto flipped = view.renderAt(imageSize);
    check(flipped.isValid());
    if (flipped.isValid())
        check(checkInstancesAt(flipped, view.camera, 0.f) == 3);
};

// Lit, with rotated, unevenly scaled and mirrored instances: the instanced
// draws match the same scene drawn once per instance.
auto tInstancedMatchesExpanded =
    test("Instancing/instancedDrawsMatchPerInstanceDraws") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = instancedQuads({1.f, -1.f, 1.f});
    auto& instances = model.nodes[0].instances;
    instances[0].rotation = Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.6f);
    instances[1].scale = {-1.3f, 0.7f, 1.f};
    instances[2].rotation =
        Quat::fromAxisAngle(normalize(Vec3 {1.f, 1.f, 0.f}), -0.5f);
    instances[2].scale = {0.8f, 1.2f, 2.f};

    auto render = [](const Model& toRender, int expectedDraws)
    {
        auto view = InstancedView {toRender, instancesCamera()};
        view.options.unlit = false;
        auto image = view.renderAt(imageSize);
        check(view.renderer.lastSceneDraws().draws == expectedDraws);
        check(view.renderer.lastSceneDraws().instances == 3);
        return image;
    };

    auto instanced = render(model, 2);
    auto expanded = render(expandInstances(model), 3);
    check(instanced.isValid() && expanded.isValid());
    if (!instanced.isValid() || !expanded.isValid())
        return;

    auto comparison = GoldenImages::compareImages(
        instanced, expanded, GoldenImages::Tolerance {}.pixelThreshold);
    check(comparison.passes(GoldenImages::Tolerance {}), comparison.describe());
    check(countPixels(instanced,
                      [](const Color& pixel) { return !isNearBlack(pixel); })
          > 0);
};

// An animated node world moves every instance with it.
auto tInstancesFollowNode = test("Instancing/instancesFollowAnimatedNode") = []
{
    if (!Device::shared().isValid())
        return;

    auto model = instancedQuads();
    auto view = InstancedView {model, instancesCamera()};
    view.nodeWorldMatrices.add(Mat4::fromTRS({0.f, 1.f, 0.f}, {}, {1.f, 1.f, 1.f}));

    auto image = view.renderAt(imageSize);
    check(image.isValid());
    if (!image.isValid())
        return;

    check(checkInstancesAt(image, view.camera, 1.f) == 3);
    check(isNearBlack(pixelAt(image, view.camera, {0.f, 0.f, 0.f})),
          "moved off origin");
};

namespace
{
InstanceBatch batchAlongX(const Array<float, 3>& offsets)
{
    auto batch = InstanceBatch {};
    for (auto offset: offsets)
    {
        batch.matrices.add(Mat4::translation({offset, 0.f, 0.f}));
        batch.placements.add(0, batch.matrices.back());
    }
    return batch;
}

GpuPrimitive unitCubeBounds()
{
    auto primitive = GpuPrimitive {};
    primitive.bounds.include(Vec3 {-.5f, -.5f, -.5f});
    primitive.bounds.include(Vec3 {.5f, .5f, .5f});
    return primitive;
}

// The view-projection camera draws a square image with.
Mat4 squareView(const OrbitCamera& camera)
{
    return camera.viewProjectionMatrix(1.f);
}

// Two rows of instances, most of them off to the sides of instancesCamera or
// behind it, one drawn blended, and a single quad on each side of the edge.
Model wideScene()
{
    auto model = instancedQuads({1.f, -1.f, 1.f});
    auto& row = model.nodes[0].instances;

    for (int i = 0; i < 40; ++i)
        row.add(TRS {{static_cast<float>(i - 20) * 1.7f, 1.4f, -1.f},
                     Quat::fromAxisAngle({0.f, 1.f, 0.f}, static_cast<float>(i)),
                     {i % 3 == 0 ? -1.f : 1.f, 1.f, 1.f}});

    row.add(TRS {{0.f, 0.f, 50.f}});

    auto glass = Material {};
    glass.alphaMode = AlphaMode::Blend;
    glass.baseColourFactor = {1.f, .3f, .2f, .5f};
    model.materials.add(glass);
    auto pane = model.meshes[0];
    pane.primitives[0].materialIndex = 1;
    model.meshes.add(pane);

    auto panes = Node {};
    panes.meshIndex = 1;
    for (int i = 0; i < 9; ++i)
        panes.instances.add(TRS {{static_cast<float>(i - 4) * 1.5f, -1.f, 1.f}});
    model.nodes.add(panes);

    for (auto x: {0.f, 30.f})
    {
        auto single = Node {};
        single.meshIndex = 0;
        single.local.translation = {x, -1.8f, 0.f};
        model.nodes.add(single);
    }

    for (int node = 1; node < model.nodes.size(); ++node)
        model.scenes[0].roots.add(node);

    return model;
}

void checkCullingKeepsTheImage(const RenderOptions& options)
{
    auto model = wideScene();
    auto render = [&](bool culls)
    {
        auto view = InstancedView {model, instancesCamera()};
        view.options = options;
        view.options.sampleCount = 1;
        view.options.frustumCulling = culls;
        view.renderAt(imageSize);
        view.camera.yaw = 0.3f;
        auto image = view.renderAt(imageSize);
        return std::pair {image, view.renderer.lastSceneDraws()};
    };

    auto [culledImage, culled] = render(true);
    auto [wholeImage, whole] = render(false);
    check(culledImage.isValid() && wholeImage.isValid());
    if (!culledImage.isValid() || !wholeImage.isValid())
        return;

    check(whole.culledDraws == 0 && whole.culledInstances == 0);
    check(culled.culledInstances > 25);
    check(culled.culledDraws > 0);
    check(culled.instances + culled.culledInstances == whole.instances);
    check(culled.draws + culled.culledDraws == whole.draws);

    auto differing = 0;
    for (int y = 0; y < imageSize; ++y)
        for (int x = 0; x < imageSize; ++x)
            if (!isNearColor(culledImage.at(x, y), wholeImage.at(x, y), 0.004f))
                ++differing;
    check(differing == 0, eacp::Strings::format("{} pixels differ", differing));
}
} // namespace

auto tCullsInstances = test("DrawCulling/keepsOnlyInstancesInView") = []
{
    auto primitive = unitCubeBounds();
    auto frustum = localFrustum(squareView(instancesCamera()), Mat4 {});
    auto gathered = GatheredTransforms {};

    auto batch = batchAlongX({-40.f, 0.5f, 40.f});
    gatherInstancesInView(frustum, primitive, false, batch, gathered);
    check(gathered.transforms.size() == 1 && gathered.numCulled == 2);
    if (gathered.transforms.size() == 1)
        check(gathered.transforms[0].model3.x == 0.5f);

    auto hidden = batchAlongX({-60.f, -50.f, 40.f});
    gatherInstancesInView(frustum, primitive, false, hidden, gathered);
    check(gathered.transforms.empty() && gathered.numCulled == 3);
};

// The node's matrix places its instances, so a moved node changes which of
// them are in view.
auto tCullsInNodeSpace = test("DrawCulling/followsTheNodesMatrix") = []
{
    auto primitive = unitCubeBounds();
    auto world = Mat4::fromTRS({80.f, 0.f, 0.f}, {}, {2.f, 2.f, 2.f});
    auto frustum = localFrustum(squareView(instancesCamera()), world);
    auto gathered = GatheredTransforms {};

    auto batch = batchAlongX({-40.f, 0.5f, 40.f});
    gatherInstancesInView(frustum, primitive, false, batch, gathered);
    check(gathered.transforms.size() == 1 && gathered.numCulled == 2);
    if (gathered.transforms.size() == 1)
        check(gathered.transforms[0].model3.x == -40.f);

    check(!isDrawInView(frustum, primitive, false));
    check(isDrawInView(
        localFrustum(squareView(instancesCamera()), Mat4 {}), primitive, false));
};

auto tKeepsDeformed = test("DrawCulling/neverCullsWhatMayLeaveItsBounds") = []
{
    auto behindCamera = Mat4::translation({0.f, 0.f, 100.f});
    auto frustum = localFrustum(squareView(instancesCamera()), behindCamera);
    auto rigid = unitCubeBounds();
    auto morphed = unitCubeBounds();
    morphed.morphTargetCount = 1;

    check(!isDrawInView(frustum, rigid, false));
    check(isDrawInView(frustum, rigid, true), "skinned");
    check(isDrawInView(frustum, morphed, false), "morphed");
    check(isDrawInView(frustum, GpuPrimitive {}, false), "without bounds");

    auto batch = batchAlongX({-40.f, 0.f, 40.f});
    auto gathered = GatheredTransforms {};
    gatherInstancesInView(frustum, rigid, true, batch, gathered);
    check(gathered.transforms.size() == 3 && gathered.numCulled == 0);
};

auto tVanished = test("DrawCulling/leavesOutOnlyWhatShrankToNothing") = []
{
    auto cube = unitCubeBounds();
    auto scaled = [](const Vec3& scale)
    { return Mat4::fromTRS({300.f, 5.f, -200.f}, {}, scale); };
    auto evenly = [&](float scale) { return scaled({scale, scale, scale}); };

    check(isVanished(cube, false, evenly(1e-4f)));
    check(isVanished(cube, false, evenly(0.f)));
    check(!isVanished(cube, false, evenly(0.001f)), "from millimetres");
    check(!isVanished(cube, false, evenly(0.01f)), "from centimetres");
    check(!isVanished(cube, false, scaled({1.f, 0.f, 1.f})), "flat");
    check(!isVanished(cube, false, scaled({1e-4f, 1.f, 1e-4f})), "a line");

    auto speck = GpuPrimitive {};
    speck.bounds.include(Vec3 {});
    speck.bounds.include(Vec3 {1e-4f, 1e-4f, 1e-4f});
    check(!isVanished(speck, false, Mat4 {}), "small but real");
    check(!isVanished(speck, false, evenly(0.001f)), "small and converted");

    auto huge = GpuPrimitive {};
    huge.bounds.include(Vec3 {-5000.f, -5000.f, -5000.f});
    huge.bounds.include(Vec3 {5000.f, 5000.f, 5000.f});
    check(!isVanished(huge, false, evenly(1e-4f)), "a metre across once scaled");

    check(!isVanished(cube, true, evenly(1e-4f)), "skinned");
    check(!isVanished(GpuPrimitive {}, false, evenly(1e-4f)), "without bounds");

    auto batch = batchAlongX({-1.f, 0.f, 1.f});
    check(isVanished(cube, false, evenly(1e-4f), &batch));
    check(!isVanished(cube, false, Mat4 {}, &batch));
    batch.matrices[0] = evenly(1e-4f);
    check(!isVanished(cube, false, Mat4 {}, &batch), "two of three are left");
};

auto tVanishedDraws = test("DrawCulling/drawsNothingForAVanishedNode") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = wideScene();
    auto draw = [&](float instancedScale, float singleScale, bool culls)
    {
        auto view = InstancedView {model, instancesCamera()};
        view.options.frustumCulling = culls;

        for (const auto& node: model.nodes)
            view.nodeWorldMatrices.add(Mat4::fromTRS(
                node.local.translation, node.local.rotation, node.local.scale));

        auto shrink = [&](int node, float scale)
        {
            view.nodeWorldMatrices[node] =
                view.nodeWorldMatrices[node] * Mat4::scale({scale, scale, scale});
        };
        shrink(0, instancedScale);
        shrink(1, instancedScale);
        shrink(2, singleScale);
        view.renderAt(imageSize);
        return view.renderer.lastSceneDraws();
    };

    auto whole = draw(1.f, 1.f, false);
    check(whole.culledDraws == 0);

    auto withoutSingle = draw(1.f, 1e-4f, false);
    check(withoutSingle.draws == whole.draws - 1);
    check(withoutSingle.culledDraws == 1 && withoutSingle.culledInstances == 1);

    auto onlySingles = draw(1e-4f, 1.f, false);
    check(onlySingles.draws == 2 && onlySingles.instances == 2);
    check(onlySingles.instances + onlySingles.culledInstances == whole.instances);

    check(draw(1e-4f, 1e-4f, true).draws == 0, "the other is out of view");
};

auto tCullingSameImage = test("DrawCulling/drawsTheSameImage") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = RenderOptions {};
    options.shadows.enabled = true;
    checkCullingKeepsTheImage(options);
};

// The second frame turns the camera, so instances the first one culled come
// into view with their motion read from its matrices.
auto tCullingSameTemporalImage = test("DrawCulling/drawsTheSameTemporalImage") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = RenderOptions {};
    options.temporalAntialiasing.enabled = true;
    checkCullingKeepsTheImage(options);
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
auto tSimpleInstancingDraws =
    test("Instancing/simpleInstancingDrawsEveryInstance") = []
{
    if (!Device::shared().isValid())
        return;

    auto result =
        importGltf(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / "SimpleInstancing.glb");
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    auto camera = OrbitCamera {};
    camera.frame(result.model->bounds);
    auto view = InstancedView {*result.model, camera};
    check(view.gpuModel.instances.size() == 1);
    check(view.gpuModel.instances[0].instanceCount() == 125);
    check(length(view.gpuModel.bounds.minimum - result.model->bounds.minimum)
          < 1e-3f);
    check(length(view.gpuModel.bounds.maximum - result.model->bounds.maximum)
          < 1e-3f);

    auto image = view.renderAt(imageSize);
    check(image.isValid());
    if (!image.isValid())
        return;

    auto covered =
        countPixels(image, [](const Color& pixel) { return !isNearBlack(pixel); });
    check(covered > imageSize * imageSize / 10, "the instance grid covers the view");

    // One primitive, no mirrored instances: one draw for all 125.
    const auto& drawn = view.renderer.lastSceneDraws();
    check(drawn.draws == 1, eacp::Strings::format("{} draws", drawn.draws));
    check(drawn.instances == 125);

    auto expanded = InstancedView {expandInstances(*result.model), camera};
    auto reference = expanded.renderAt(imageSize);
    check(expanded.renderer.lastSceneDraws().draws == 125);
    check(reference.isValid());
    if (!reference.isValid())
        return;

    auto comparison = GoldenImages::compareImages(
        image, reference, GoldenImages::Tolerance {}.pixelThreshold);
    check(comparison.passes(GoldenImages::Tolerance {}), comparison.describe());
};
#endif
