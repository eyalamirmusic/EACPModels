#include "GoldenImages.h"
#include "GoldenScenes.h"
#include "LargeShaderDevice.h"
#include "RenderTestHelpers.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsRender/Tracing/TracedScene.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::Graphics::Image;

// What a frame leaves out or keeps from the last one (InstanceCuller, the
// shadow maps drawn in turn, DepthPriming) must not show.
namespace CullingRenderTests
{
namespace
{
using GoldenScenes::overheadCamera;
using GoldenScenes::shadowOptions;
using RenderTestHelpers::cubeNode;

constexpr auto cullingImageSize = 160;
constexpr auto spacing = 0.9f;
constexpr auto perSide = 11;

struct FieldView final : ModelImageView
{
    FieldView(const Model& model,
              const RenderOptions& optionsToUse,
              const Vector<PunctualLight>& lights,
              const SceneCamera& cameraToUse)
        : ModelImageView(GpuModel::upload(model), cameraToUse, optionsToUse)
    {
        replaceLights(gpuModel, lights);
        renderer.setEnvironment(EnvironmentLighting::neutral());
    }

    void render(eacp::GPU::Frame& frame) override
    {
        auto deformation = ModelDeformation {};
        deformation.nodeWorldMatrices = nodeWorldMatrices;
        renderer.render(frame, gpuModel, camera, options, deformation);
    }

    Vector<Mat4> nodeWorldMatrices;
};

// A square of turned and stretched cubes over a ground, all of one draw.
Model cubeField()
{
    auto model = makeGroundAndCube();
    model.nodes[0].local.scale = {4.f, 1.f, 4.f};
    auto& instances = model.nodes[cubeNode].instances;

    for (int i = 0; i < perSide * perSide; ++i)
    {
        auto column = static_cast<float>(i % perSide - perSide / 2);
        auto row = static_cast<float>(i / perSide - perSide / 2);
        auto turned =
            Quat::fromAxisAngle({0.f, 1.f, 0.f}, static_cast<float>(i) * 0.7f);
        auto height = i % 7 == 0 ? 1.8f : 0.7f;
        instances.add(TRS {
            {column * spacing, 0.f, row * spacing}, turned, {0.6f, height, 0.6f}});
    }

    return model;
}

Mesh ballMesh()
{
    auto mesh = Mesh {};
    mesh.primitives.add(makeUvSphere({.radius = 0.5f}));
    mesh.bounds = mesh.primitives[0].bounds;
    return mesh;
}

// Low enough to look past most of the field, turned a step at a time.
SceneCamera turningCamera(int step)
{
    auto orbit = OrbitCamera {};
    orbit.target = {0.13f * static_cast<float>(step), 0.4f, 0.f};
    orbit.yaw = 0.55f * static_cast<float>(step);
    orbit.pitch = 0.35f;
    orbit.distance = 2.f;
    orbit.nearPlane = 0.05f;
    orbit.farPlane = 50.f;
    return orbit.sceneCamera();
}

// A CPU draws a third of the turn's steps, as far round.
int cameraStride()
{
    return fewerOnTheCpu(1, 3);
}

Vector<PunctualLight> everyShadowKind()
{
    return {makeSunLight({1.f, -0.5f, 0.3f}),
            makePointLight({-1.f, 2.5f, 0.f}),
            makeSpotLight({2.f, 3.f, 1.f}, {0.f, 0.f, 0.f})};
}

FieldView viewOf(const Model& model,
                 const RenderOptions& options,
                 const Vector<PunctualLight>& lights,
                 const SceneCamera& camera = overheadCamera())
{
    return FieldView {model, options, lights, camera};
}

// A mesh of unknown extent is always drawn.
void neverCull(GpuModel& model)
{
    for (auto& mesh: model.meshes)
        mesh.bounds = {};
}

void checkSame(const Image& a, const Image& b, int tolerance, std::string_view why)
{
    check(a.isValid() && b.isValid());

    if (!a.isValid() || !b.isValid())
        return;

    auto difference = GoldenImages::compareImages(a, b, tolerance);
    check(difference.maxError <= tolerance,
          eacp::Strings::format("{}: {}", why, difference.describe()));
}

bool differs(const Image& a, const Image& b)
{
    return a.isValid() && b.isValid()
           && GoldenImages::compareImages(a, b, 8).overThresholdFraction > 0.002f;
}

void checkCullingShowsNothing(const RenderOptions& options, bool sways)
{
    auto model = cubeField();

    if (sways)
    {
        auto leaf = model.materials[0];
        leaf.name = "Leaf";
        model.materials.add(leaf);

        for (auto& primitive: model.meshes[1].primitives)
        {
            primitive.materialIndex = 1;

            for (auto& vertex: primitive.vertices)
                vertex.uv1 = {1.f, 0.35f};
        }
    }

    auto culled = viewOf(model, options, everyShadowKind());
    auto whole = viewOf(model, options, everyShadowKind());
    neverCull(whole.gpuModel);

    if (sways)
    {
        letSway(culled.gpuModel, model, {"Leaf"});
        letSway(whole.gpuModel, model, {"Leaf"});
    }

    auto fewest = perSide * perSide + 1;

    for (int step = 0; step < 12; step += cameraStride())
    {
        for (auto* view: {&culled, &whole})
        {
            view->camera = turningCamera(step);
            view->options.timeSeconds = 0.4f * static_cast<float>(step);
        }

        checkSame(culled.renderImage(cullingImageSize, cullingImageSize),
                  whole.renderImage(cullingImageSize, cullingImageSize),
                  0,
                  eacp::Strings::format("camera step {}", step));
        check(whole.renderer.lastSceneDraws().instances == perSide * perSide + 1);

        if (sways)
        {
            auto blown = whole.renderImage(cullingImageSize, cullingImageSize);
            whole.options.wind.enabled = false;
            check(differs(blown,
                          whole.renderImage(cullingImageSize, cullingImageSize)),
                  "the wind moves the picture");
            whole.options.wind.enabled = true;
        }

        fewest = std::min(fewest, culled.renderer.lastSceneDraws().instances);
    }

    // Around what sways it keeps as much as the wind could blow in.
    check(fewest < (sways ? perSide * perSide : perSide * perSide / 2),
          eacp::Strings::format("at the least {} instances were drawn", fewest));
}

RenderOptions inTurn(const RenderOptions& options)
{
    auto result = options;
    result.shadows.farCascadeInterval = 2;
    result.shadows.pointFacesPerFrame = 2;
    return result;
}

Image drawnAfresh(const Model& model,
                  const Vector<PunctualLight>& lights,
                  const SceneCamera& camera = overheadCamera(),
                  const Vector<Mat4>& nodeWorldMatrices = {})
{
    auto view = viewOf(model, inTurn(shadowOptions(true)), lights, camera);
    view.nodeWorldMatrices = nodeWorldMatrices;
    return view.renderImage(cullingImageSize, cullingImageSize);
}

Image afterFrames(FieldView& view, int frames)
{
    auto image = Image {};

    for (int i = 0; i < frames; ++i)
        image = view.renderImage(cullingImageSize, cullingImageSize);

    return image;
}

// Six cube faces at two a frame, and the far cascades every other one.
constexpr auto framesToRedrawAll = 3;
} // namespace
} // namespace CullingRenderTests

using namespace CullingRenderTests;

auto tCullingTurns = test("Culling/aTurningCameraMissesNoInstanceNorItsShadow") = []
{
    if (drawsLargeShaders())
        checkCullingShowsNothing(shadowOptions(true), false);
};

auto tCullingSways = test("Culling/plantsBlownIntoViewAreDrawn") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = shadowOptions(true);
    options.gBuffer = true;
    options.wind = {.enabled = true,
                    .heading = {0.8f, 0.6f},
                    .strength = 1.f,
                    .gusts = 1.f,
                    .reach = 1.6f};
    checkCullingShowsNothing(options, true);
};

auto tCullingWind = test("Culling/noWindMovesAPlantPastWhatCullingLeaves") = []
{
    auto farthest = 0.f;

    for (int i = 0; i < 200000; ++i)
    {
        auto n = static_cast<float>(i);
        auto shift = Blocks::windShift<float>({std::fmod(n * 0.37f, 40.f),
                                               std::fmod(n * 0.73f, 40.f),
                                               std::fmod(n * 0.11f, 9.f),
                                               std::fmod(n * 0.19f, 9.f),
                                               1.f,
                                               std::fmod(n * 0.61803f, 1.f),
                                               0.8f,
                                               0.6f,
                                               1.f,
                                               1.f,
                                               n * 0.013f});
        farthest = std::max(farthest, length(Vec3 {shift.x, shift.y, shift.z}));
    }

    auto values = Blocks::WindValues {};
    values.moments.x = 1.f;
    check(farthest <= Blocks::longestWindShift(values),
          eacp::Strings::format("{:.3f} for a push of 1", farthest));
};

auto tCullingOutside = test("Culling/aCasterOutOfViewStillCastsIntoIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto lights = Vector<PunctualLight> {makeSunLight({1.f, -0.6f, 0.f})};

    // Straight down onto the ground the cube's shadow falls on.
    auto orbit = OrbitCamera {};
    orbit.target = {1.35f, 0.f, 0.f};
    orbit.pitch = 1.5f;
    orbit.distance = 1.1f;
    orbit.nearPlane = 0.05f;
    orbit.farPlane = 50.f;
    auto camera = orbit.sceneCamera();

    auto view = viewOf(model, shadowOptions(true), lights, camera);
    auto shadowed = view.renderImage(cullingImageSize, cullingImageSize);
    check(view.renderer.lastSceneDraws().draws == 1, "the cube is out of view");

    auto lit = viewOf(model, shadowOptions(false), lights, camera);
    check(differs(shadowed, lit.renderImage(cullingImageSize, cullingImageSize)),
          "its shadow is not");

    auto whole = viewOf(model, shadowOptions(true), lights, camera);
    neverCull(whole.gpuModel);
    checkSame(
        shadowed, whole.renderImage(cullingImageSize, cullingImageSize), 0, "whole");
};

// The cubes become balls, which have triangles to spare.
auto tCoarserLevels = test("Culling/distantDetailDrawsCoarserUnseen") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = cubeField();
    auto material = model.meshes[1].primitives[0].materialIndex;
    model.meshes[1] = ballMesh();
    model.meshes[1].primitives[0].materialIndex = material;

    auto upload = UploadSettings {};
    upload.coarserDetailShares = {0.5f, 0.2f, 0.05f};

    auto options = shadowOptions(true);
    options.detailPixelError = 0.5f;
    options.shadows.detailTexelError = 0.5f;
    auto coarser = viewOf(model, options, everyShadowKind());
    coarser.gpuModel = GpuModel::upload(model, upload);
    replaceLights(coarser.gpuModel, everyShadowKind());
    auto finest = viewOf(model, options, everyShadowKind());

    const auto& primitive = coarser.gpuModel.meshes[1].primitives[0];
    check(primitive.coarserLevels.size() == 3);
    check(primitive.levelWithin(0.f) == 0 && primitive.levelWithin(1.f) == 3);
    check(finest.gpuModel.meshes[1].primitives[0].coarserLevels.empty());

    for (auto* view: {&coarser, &finest})
        view->camera = turningCamera(1);

    auto fine = finest.renderImage(cullingImageSize, cullingImageSize);
    auto near = coarser.renderImage(cullingImageSize, cullingImageSize);
    check(near.isValid() && fine.isValid());

    if (!near.isValid() || !fine.isValid())
        return;

    // Without antialiasing, half a pixel flips a few pixels of the outlines.
    auto changedShare = [&](const Image& image)
    { return GoldenImages::compareImages(image, fine, 24).overThresholdFraction; };
    auto unseen = changedShare(near);
    check(unseen < 0.015f,
          eacp::Strings::format("{} of the pixels changed", unseen));

    auto drawn = coarser.renderer.lastSceneDraws();
    auto expected = finest.renderer.lastSceneDraws();
    check(drawn.instances == expected.instances
              && drawn.culledInstances == expected.culledInstances,
          "every level's instances are drawn once");

    coarser.options.detailPixelError = 400.f;
    check(changedShare(coarser.renderImage(cullingImageSize, cullingImageSize))
              > 3.f * unseen,
          "and the coarsest shows");

    coarser.options.detailPixelError = 0.f;
    coarser.options.shadows.detailTexelError = 0.f;
    checkSame(coarser.renderImage(cullingImageSize, cullingImageSize),
              fine,
              0,
              "the finest");
};

auto tDetailView = test("Culling/detailFollowsDistanceAndLens") = []
{
    if (!eacp::GPU::Device::shared().isValid())
        return;

    auto model = Model {};
    model.meshes.add(ballMesh());
    auto uploaded = GpuModel::upload(model, {.coarserDetailShares = {0.5f, 0.1f}});
    const auto& primitive = uploaded.meshes[0].primitives[0];

    auto camera = SceneCamera {};
    auto levelAt = [&](float distance, float pixels)
    {
        return DetailView::from(camera, 1080, pixels)
            .levelFor(primitive, {{0.f, 0.f, -distance}, 0.5f}, 1.f);
    };

    check(levelAt(0.4f, 1.f) == 0, "from inside its bounds");
    check(levelAt(5000.f, 1.f) == 2);
    check(levelAt(5000.f, 0.f) == 0, "no error is allowed");

    auto previous = 0;

    for (auto distance = 1.f; distance < 5000.f; distance *= 1.5f)
    {
        auto level = levelAt(distance, 1.f);
        check(level >= previous);
        previous = level;
    }

    auto reach = [&]
    {
        auto distance = 1.f;

        while (levelAt(distance, 1.f) == 0 && distance < 5000.f)
            distance *= 1.1f;

        return distance;
    };

    auto wide = reach();
    camera.verticalFov *= 0.25f;
    check(reach() > 2.f * wide, "a long lens keeps detail further out");
};

auto tPosedTraces = test("Culling/onlyMovedNodesAreTracedAgain") = []
{
    if (!eacp::GPU::Device::shared().isValid())
        return;

    auto model = cubeField();
    auto uploaded = GpuModel::upload(model);
    auto worlds = worldMatrices(model);
    auto deformation = ModelDeformation {};
    deformation.nodeWorldMatrices = worlds;

    auto posed = PosedTraceInstances {};
    posed.reset(uploaded);
    check(!posed.pose(uploaded, deformation), "nothing moved");

    auto rest = posed.get();
    auto lift = Mat4::translation({0.f, 2.f, 0.f});
    worlds[cubeNode] = lift * worlds[cubeNode];
    deformation.nodeWorldMatrices = worlds;
    check(posed.pose(uploaded, deformation), "the cubes moved");
    check(!posed.pose(uploaded, deformation), "and then stayed");

    auto lifted = 0;

    for (int i = 0; i < rest.size(); ++i)
    {
        auto height = [i](const Vector<Blocks::TraceInstance>& instances)
        { return instances[i].transform.column(3).y; };
        auto rise = height(posed.get()) - height(rest);
        check(std::abs(rise) < 1e-4f || std::abs(rise - 2.f) < 1e-4f);
        lifted += rise > 1.f ? 1 : 0;
    }

    check(rest.size() > perSide * perSide && lifted == perSide * perSide);
};

auto tHeldStill = test("Culling/shadowMapsDrawnInTurnAreThoseDrawnAtOnce") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = cubeField();
    auto lights = everyShadowKind();
    auto view = viewOf(model, inTurn(shadowOptions(true)), lights);
    auto expected = drawnAfresh(model, lights);
    checkSame(afterFrames(view, 1), expected, 0, "the first frame draws them all");
    auto passes = view.renderer.shadowFrame().counts.mapsDrawn;

    for (int i = 0; i < fewerOnTheCpu(6, framesToRedrawAll); ++i)
    {
        checkSame(afterFrames(view, 1), expected, 0, "a later frame");
        check(view.renderer.shadowFrame().counts.mapsDrawn < passes, "draws fewer");
    }
};

auto tHeldLights = test("Culling/heldShadowsFollowTheirLights") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = cubeField();
    auto lights = everyShadowKind();
    auto view = viewOf(model, inTurn(shadowOptions(true)), lights);
    auto before = afterFrames(view, 4);

    auto moved = lights;
    moved[0].direction = normalize(Vec3 {0.6f, -0.7f, -0.5f});
    moved[1].position += Vec3 {0.7f, 0.f, 0.4f};
    replaceLights(view.gpuModel, moved);
    auto expected = drawnAfresh(model, moved);
    check(differs(before, expected), "the lights moved the shadows");
    checkSame(afterFrames(view, 1), expected, 0, "at once, after a long way");

    auto shaken = moved;
    shaken[1].position += Vec3 {0.05f, 0.f, 0.f};
    replaceLights(view.gpuModel, shaken);
    checkSame(afterFrames(view, framesToRedrawAll),
              drawnAfresh(model, shaken),
              0,
              "a turn later, after a shake");
};

auto tHeldCasters = test("Culling/heldShadowsFollowTheirCasters") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto lights = everyShadowKind();
    auto rest = worldMatrices(model);
    auto moved = rest;
    moved[cubeNode] = Mat4::translation({0.5f, 0.1f, 0.4f}) * rest[cubeNode];

    auto view = viewOf(model, inTurn(shadowOptions(true)), lights);
    view.nodeWorldMatrices = rest;
    auto before = afterFrames(view, 4);
    view.nodeWorldMatrices = moved;
    auto expected = drawnAfresh(model, lights, overheadCamera(), moved);
    check(differs(before, expected), "the cube moved");
    checkSame(
        afterFrames(view, framesToRedrawAll), expected, 0, "a turn after it moved");

    // Its lights go out, it moves back, and they come on again.
    replaceLights(view.gpuModel, {});
    view.nodeWorldMatrices = rest;
    afterFrames(view, 2);
    replaceLights(view.gpuModel, lights);
    checkSame(afterFrames(view, 1),
              drawnAfresh(model, lights, overheadCamera(), rest),
              0,
              "as soon as the lights are back");
};

auto tHeldCamera = test("Culling/heldShadowsFollowTheCamera") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = cubeField();
    auto lights = everyShadowKind();
    auto view = viewOf(model, inTurn(shadowOptions(true)), lights, turningCamera(0));

    // A map held for a frame stands up to a few texels from the one the new
    // camera would fit, so only the edges of shadows may differ.
    for (int step = 0; step < fewerOnTheCpu(6, framesToRedrawAll + 1); ++step)
    {
        view.camera = turningCamera(step);
        auto held = afterFrames(view, 1);
        auto fresh = drawnAfresh(model, lights, view.camera);
        check(held.isValid() && fresh.isValid());

        if (held.isValid() && fresh.isValid())
        {
            auto difference = GoldenImages::compareImages(held, fresh, 24);
            check(difference.overThresholdFraction < 0.005f,
                  eacp::Strings::format("step {}: {}", step, difference.describe()));
        }
    }
};

auto tPrimedDepth = test("Culling/theGBuffersDepthHidesNothingThatShows") = []
{
    if (!drawsLargeShaders())
        return;

    // Half the cubes' corners cut away: what the primed depth is for.
    auto model = cubeField();
    auto cutOut = model.materials[0];
    cutOut.alphaMode = AlphaMode::Mask;
    cutOut.alphaCutoff = 0.5f;
    cutOut.doubleSided = true;
    model.materials.add(cutOut);

    for (auto& primitive: model.meshes[1].primitives)
    {
        primitive.materialIndex = 1;

        for (int i = 0; i < primitive.vertices.size(); ++i)
            primitive.vertices[i].colour.w = i % 2 == 0 ? 1.f : 0.f;
    }

    auto plain = viewOf(model, shadowOptions(true), everyShadowKind());
    auto options = shadowOptions(true);
    options.gBuffer = true;
    auto primed = viewOf(model, options, everyShadowKind());

    for (int step = 0; step < 8; step += cameraStride())
    {
        plain.camera = turningCamera(step);
        primed.camera = plain.camera;
        checkSame(primed.renderImage(cullingImageSize, cullingImageSize),
                  plain.renderImage(cullingImageSize, cullingImageSize),
                  1,
                  eacp::Strings::format("camera step {}", step));
    }
};
