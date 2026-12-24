#include "GoldenImages.h"
#include "GoldenScenes.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <cmath>
#include <optional>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Device;
using eacp::Graphics::Image;

namespace ShadowRenderTests
{
namespace
{
using GoldenScenes::overheadCamera;
using GoldenScenes::shadowImageSize;
using GoldenScenes::shadowOptions;

struct Rendered
{
    Image image;
    ShadowFrame shadows;
};

Rendered renderShadowScene(const Model& model,
                           const Vector<PunctualLight>& lights,
                           bool shadows,
                           const SceneCamera& camera = overheadCamera())
{
    auto view =
        ModelImageView {GpuModel::upload(model), camera, shadowOptions(shadows)};
    replaceLights(view.gpuModel, lights);
    view.renderer.setEnvironment(EnvironmentLighting::neutral());
    auto image = view.renderImage(shadowImageSize, shadowImageSize);
    return {image, view.renderer.shadowFrame()};
}

int castersOffered(const ShadowFrame& frame)
{
    return frame.counts.draws + frame.counts.culledDraws;
}

float brightnessAt(const Image& image, const SceneCamera& camera, const Vec3& point)
{
    return brightness(pixelAt(image, camera.viewProjection(1.f), point));
}

// Where the cube's centre throws its shadow onto the ground.
Vec3 groundShadowOf(const Vec3& centre, const PunctualLight& light)
{
    auto travel = light.type == LightType::Directional ? light.direction
                                                       : centre - light.position;
    return centre + travel * (centre.y / -travel.y);
}

void checkCubeShadow(const PunctualLight& light, std::string_view name)
{
    if (!drawsLargeShaders())
        return;

    auto lights = Vector<PunctualLight> {light};
    auto camera = overheadCamera();
    auto lit = renderShadowScene(makeGroundAndCube(), lights, false);
    auto shadowed = renderShadowScene(makeGroundAndCube(), lights, true);
    check(lit.image.isValid() && shadowed.image.isValid());
    check(shadowed.shadows.hasMaps());

    if (!lit.image.isValid() || !shadowed.image.isValid())
        return;

    GoldenImages::saveRender(shadowed.image, name);

    auto under = groundShadowOf({0.f, 0.8f, 0.f}, light);
    auto open = Vec3 {-1.3f, 0.f, 1.2f};

    auto shadowLit = brightnessAt(lit.image, camera, under);
    auto shadowDark = brightnessAt(shadowed.image, camera, under);
    auto openLit = brightnessAt(lit.image, camera, open);
    auto openShadowed = brightnessAt(shadowed.image, camera, open);

    check(
        shadowLit - shadowDark > 0.2f,
        eacp::Strings::format("the ground under the cube darkens: {:.3f} -> {:.3f}",
                              shadowLit,
                              shadowDark));
    check(std::abs(openShadowed - openLit) < 0.02f, "open ground keeps its light");

    auto change = brightnessChange(lit.image, shadowed.image, 0.05f);
    check(change.darkened > 0.01f);
    check(change.largestBrightening < 0.02f, "shadows only take light away");
}

void checkNoAcne(const PunctualLight& light)
{
    if (!drawsLargeShaders())
        return;

    auto lights = Vector<PunctualLight> {light};
    auto lit = renderShadowScene(makeGroundAndCube(false), lights, false);
    auto shadowed = renderShadowScene(makeGroundAndCube(false), lights, true);
    check(shadowed.shadows.hasMaps());

    if (!lit.image.isValid() || !shadowed.image.isValid())
        return;

    auto change = brightnessChange(lit.image, shadowed.image, 3.f / 255.f);
    check(change.darkened < 0.002f,
          eacp::Strings::format("{:.3f}% of a flat lit plane darkened",
                                change.darkened * 100.f));
}
} // namespace
} // namespace ShadowRenderTests

using namespace ShadowRenderTests;

auto tSunShadow = test("Shadows/directionalLightShadowsTheGroundUnderTheCube") = []
{ checkCubeShadow(makeSunLight({1.f, -1.2f, 0.3f}), "CubeShadowSun"); };

auto tPointShadow = test("Shadows/pointLightShadowsTheGroundUnderTheCube") = []
{ checkCubeShadow(makePointLight({-1.f, 2.5f, 0.f}), "CubeShadowPoint"); };

auto tSpotShadow = test("Shadows/spotLightShadowsTheGroundUnderTheCube") = []
{
    checkCubeShadow(makeSpotLight({-1.f, 2.5f, 0.f}, {0.5f, 0.f, 0.f}),
                    "CubeShadowSpot");
};

auto tGlassShadows = test("Shadows/mostlyTransmissiveMaterialsCastNoShadow") = []
{
    if (!drawsLargeShaders())
        return;

    struct Pane
    {
        std::string_view name;
        float transmission = 0.f;
        bool volume = false;
        bool casts = true;
    };

    auto panes = Array<Pane, 4> {Pane {"opaque"},
                                 Pane {"thin glass", 1.f, false, false},
                                 Pane {"water", 1.f, true, false},
                                 Pane {"a mostly opaque pane", 0.25f}};
    auto lights =
        Array<PunctualLight, 3> {makeSunLight({1.f, -1.2f, 0.3f}),
                                 makePointLight({-1.f, 2.5f, 0.f}),
                                 makeSpotLight({-1.f, 2.5f, 0.f}, {0.5f, 0.f, 0.f})};
    auto camera = overheadCamera();

    for (const auto& pane: panes)
    {
        auto model = makeGroundAndCube();
        auto material = model.materials[0];

        if (pane.transmission > 0.f)
            material.transmission = TransmissionLayer {.factor = pane.transmission};

        if (pane.volume)
            material.volume = VolumeLayer {.thicknessFactor = 0.3f};

        model.materials.add(material);
        model.meshes[1].primitives[0].materialIndex = 1;

        for (const auto& light: lights)
        {
            auto rig = Vector<PunctualLight> {light};
            auto lit = renderShadowScene(model, rig, false);
            auto shadowed = renderShadowScene(model, rig, true);
            check(castersOffered(shadowed.shadows)
                  == shadowed.shadows.counts.mapsDrawn * (pane.casts ? 2 : 1));

            if (!lit.image.isValid() || !shadowed.image.isValid())
                return;

            auto under = groundShadowOf({0.f, 0.8f, 0.f}, light);
            auto lost = brightnessAt(lit.image, camera, under)
                        - brightnessAt(shadowed.image, camera, under);
            check(pane.casts ? lost > 0.2f : std::abs(lost) < 0.02f,
                  eacp::Strings::format(
                      "under {} the ground loses {:.3f}", pane.name, lost));
        }
    }
};

auto tSunAcne = test("Shadows/flatPlaneUnderTheSunHasNoAcne") = []
{
    checkNoAcne(makeSunLight({0.7f, -0.7f, 0.2f}));
    checkNoAcne(makeSunLight({1.f, -0.35f, 0.2f}));
};

auto tLocalAcne = test("Shadows/flatPlaneUnderLocalLightsHasNoAcne") = []
{
    checkNoAcne(makePointLight({-0.5f, 1.5f, 0.3f}));
    checkNoAcne(makeSpotLight({-1.5f, 2.f, 1.f}, {0.f, 0.f, 0.f}));
};

auto tShadowsOff = test("Shadows/lightsThatCastNoShadowLeaveTheImageAsItWas") = []
{
    if (!drawsLargeShaders())
        return;

    auto light = makeSunLight({1.f, -1.2f, 0.3f});
    light.castsShadows = false;
    auto lights = Vector<PunctualLight> {light};

    auto off = renderShadowScene(makeGroundAndCube(), lights, false);
    auto on = renderShadowScene(makeGroundAndCube(), lights, true);
    check(!on.shadows.hasMaps());

    if (!off.image.isValid() || !on.image.isValid())
        return;

    auto same = GoldenImages::compareImages(on.image, off.image, 0);
    check(same.maxError == 0, same.describe());
};

auto tShadowFrame = test("Shadows/theFrameRecordsWhatItDrew") = []
{
    if (!drawsLargeShaders())
        return;

    auto lights =
        Vector<PunctualLight> {makeSunLight({1.f, -1.2f, 0.3f}),
                               makePointLight({-1.f, 2.5f, 0.f}),
                               makeSpotLight({-1.f, 2.5f, 0.f}, {0.5f, 0.f, 0.f})};
    auto rendered = renderShadowScene(makeGroundAndCube(), lights, true);

    check(rendered.shadows.cascades.size() == maxShadowCascades);
    check(rendered.shadows.spotViewProjections.size() == 1);
    check(rendered.shadows.pointRange.has_value());
    check(rendered.shadows.counts.mapsDrawn
          == maxShadowCascades + 1 + cubeFaceCount);
    check(rendered.shadows.counts.mapsReused == 0);
    check(castersOffered(rendered.shadows) == rendered.shadows.counts.mapsDrawn * 2);
    check(rendered.shadows.counts.culledDraws > 0,
          "some of the cube's faces look away from both");
};

auto tInstancedShadows = test("Shadows/everyInstanceOfAnInstancedMeshCasts") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto spacing = 1.2f;
    auto offsets = Array<float, 3> {-spacing, 0.f, spacing};
    auto model = makeGroundAndCube();
    for (auto x: offsets)
        model.nodes[1].instances.add(TRS {{x, 0.f, 0.f}, {}, {1.f, 1.f, 1.f}});

    auto light = makeSunLight({1.f, -1.2f, 0.3f});
    auto lights = Vector<PunctualLight> {light};
    auto camera = overheadCamera();
    auto lit = renderShadowScene(model, lights, false);
    auto shadowed = renderShadowScene(model, lights, true);
    check(castersOffered(shadowed.shadows) == shadowed.shadows.counts.mapsDrawn * 2,
          "the ground and one instanced draw per shadow map pass");

    if (!lit.image.isValid() || !shadowed.image.isValid())
        return;

    for (auto x: offsets)
    {
        auto under = groundShadowOf({x, 0.8f, 0.f}, light);
        auto before = brightnessAt(lit.image, camera, under);
        auto after = brightnessAt(shadowed.image, camera, under);
        check(before - after > 0.2f,
              eacp::Strings::format(
                  "instance at x = {:.1f} shadows the ground: {:.3f} -> {:.3f}",
                  x,
                  before,
                  after));
    }
};

// Every map kind (cascades, a spot layer, the point cube's faces) drawn from
// instanced casters, one of them mirrored, against the same scene with each
// instance a node of its own.
auto tInstancedShadowsMatch =
    test("Shadows/instancedCastersMatchPerInstanceCasters") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto& instances = model.nodes[1].instances;
    instances.add(TRS {{-1.2f, 0.f, 0.f}, {}, {1.f, 1.f, 1.f}});
    instances.add(TRS {{0.f, 0.2f, 0.f},
                       Quat::fromAxisAngle({0.f, 1.f, 0.f}, 0.7f),
                       {-1.f, 1.f, 1.f}});
    instances.add(TRS {{1.2f, 0.f, 0.3f}, {}, {0.7f, 1.4f, 0.7f}});

    auto lights =
        Vector<PunctualLight> {makeSunLight({1.f, -1.2f, 0.3f}),
                               makePointLight({-1.f, 2.5f, -0.6f}),
                               makeSpotLight({0.8f, 2.2f, 1.2f}, {0.f, 0.f, 0.f})};

    auto instanced = renderShadowScene(model, lights, true);
    auto expanded = renderShadowScene(expandInstances(model), lights, true);
    auto maps = instanced.shadows.counts.mapsDrawn;
    check(castersOffered(instanced.shadows) == maps * 3, "ground + two batches");
    check(castersOffered(expanded.shadows) == expanded.shadows.counts.mapsDrawn * 4);

    if (!instanced.image.isValid() || !expanded.image.isValid())
        return;

    auto comparison = GoldenImages::compareImages(
        instanced.image, expanded.image, GoldenImages::Tolerance {}.pixelThreshold);
    check(comparison.passes(GoldenImages::Tolerance {}), comparison.describe());
};

namespace ShadowRenderTests
{
namespace
{
constexpr auto everyMap = maxShadowCascades + 1 + cubeFaceCount;

Vector<PunctualLight> oneLightOfEachKind()
{
    return {makeSunLight({1.f, -1.2f, 0.3f}),
            makePointLight({-1.f, 2.5f, -0.6f}, 6.f),
            makeSpotLight({0.8f, 2.2f, 1.2f}, {0.f, 0.f, 0.f}, 6.f)};
}

int addCube(Model& model, const Vec3& position)
{
    auto node = Node {};
    node.meshIndex = model.nodes[1].meshIndex;
    node.local.translation = position;
    model.nodes.add(node);
    return model.nodes.size() - 1;
}

// The ground and its cube, a row of instances running out of every light's
// reach, a cube out of the camera's view that the sun throws into it, and one
// far off.
Model spreadCasters()
{
    auto model = makeGroundAndCube();
    auto row = Node {};
    row.meshIndex = model.nodes[1].meshIndex;

    for (int i = 0; i < 24; ++i)
        row.instances.add(TRS {
            {static_cast<float>(i - 6) * 1.5f, 0.f, -1.5f}, {}, {0.4f, 0.4f, 0.4f}});

    model.nodes.add(row);
    addCube(model, {-4.f, 4.8f, 0.f});
    addCube(model, {20.f, 0.f, 20.f});
    return model;
}

struct ShadowStage
{
    explicit ShadowStage(const Model& model)
        : view(GpuModel::upload(model), overheadCamera(), shadowOptions(true))
    {
        replaceLights(view.gpuModel, oneLightOfEachKind());
        view.renderer.setEnvironment(EnvironmentLighting::neutral());
    }

    Image render() { return view.renderImage(shadowImageSize, shadowImageSize); }

    const ShadowDraws& counts() const { return view.renderer.shadowFrame().counts; }

    void place(int node, const Vec3& position, float scale = 1.f)
    {
        for (auto& instance: view.gpuModel.instances)
            if (instance.nodeIndex == node)
                instance.worldMatrix =
                    Mat4::fromTRS(position, {}, {scale, scale, scale});
    }

    // What the same frame looks like with every caster in every map and no map
    // kept, by a renderer that never drew before.
    Image renderAfresh()
    {
        auto shadows = view.options.shadows;
        view.options.shadows.cullCasters = false;
        view.options.shadows.reuseMaps = false;
        auto image = renderByAnother();
        view.options.shadows = shadows;
        return image;
    }

    // The same frame by a renderer that never drew before.
    Image renderByAnother()
    {
        auto renderer = std::move(view.renderer);
        view.renderer = Renderer {};
        view.renderer.setEnvironment(EnvironmentLighting::neutral());
        auto image = render();
        view.renderer = std::move(renderer);
        return image;
    }

    int drawAfterStep(const Vec3& by)
    {
        auto& camera = view.camera;
        camera.eye = camera.eye + by;
        camera.view = camera.view * Mat4::translation(by * -1.f);
        render();
        return counts().mapsDrawn;
    }

    ModelImageView view;
};

void checkSameImage(const Image& image, const Image& expected, std::string_view what)
{
    check(image.isValid() && expected.isValid());

    if (!image.isValid() || !expected.isValid())
        return;

    auto comparison = GoldenImages::compareImages(image, expected, 0);
    check(comparison.maxError == 0,
          eacp::Strings::format("{}: {}", what, comparison.describe()));
}

bool imagesDiffer(const Image& a, const Image& b)
{
    return a.isValid() && b.isValid()
           && GoldenImages::compareImages(a, b, 0).maxError > 0;
}
} // namespace
} // namespace ShadowRenderTests

auto tCullsShadowMaps = test("ShadowCulling/everyMapDrawsTheSameShadows") = []
{
    if (!drawsLargeShaders())
        return;

    auto stage = ShadowStage {spreadCasters()};
    auto culled = stage.render();
    auto counts = stage.counts();
    check(counts.mapsDrawn == everyMap);
    check(counts.culledDraws > 0 && counts.culledInstances > everyMap * 10,
          eacp::Strings::format("{} draws and {} instances culled",
                                counts.culledDraws,
                                counts.culledInstances));
    check(counts.draws + counts.culledDraws == everyMap * 5);
    check(counts.instances + counts.culledInstances == everyMap * 28);
    checkSameImage(culled, stage.renderAfresh(), "culled");

    stage.view.options.shadows.cullCasters = false;
    stage.render();
    check(stage.counts().culledInstances == 0);
    check(stage.counts().instances == everyMap * 28);
};

auto tReusesMaps = test("ShadowReuse/aStillSceneKeepsItsMaps") = []
{
    if (!drawsLargeShaders())
        return;

    auto stage = ShadowStage {spreadCasters()};
    auto first = stage.render();
    auto second = stage.render();
    check(stage.counts().mapsDrawn == 0 && stage.counts().mapsReused == everyMap);
    check(stage.view.renderer.lastSceneDraws().shadows == stage.counts());
    checkSameImage(second, first, "the kept maps");

    stage.view.options.shadows.reuseMaps = false;
    stage.render();
    check(stage.counts().mapsDrawn == everyMap, "asked to draw them all");
};

auto tFollowsCasters =
    test("ShadowReuse/aMovedCasterMovesItsShadowTheSameFrame") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto mover = addCube(model, {0.f, 0.f, -1.1f});
    auto outsider = addCube(model, {30.f, 0.f, 30.f});
    auto stage = ShadowStage {model};
    replaceLights(stage.view.gpuModel,
                  {makeSpotLight({0.8f, 2.2f, 1.2f}, {0.f, 0.f, 0.f}, 6.f)});

    auto before = stage.render();
    check(stage.counts().mapsDrawn == 1);

    stage.place(mover, {-0.3f, 0.3f, -0.9f});
    auto after = stage.render();
    check(stage.counts().mapsDrawn == 1 && stage.counts().mapsReused == 0);
    check(imagesDiffer(after, before));
    checkSameImage(after, stage.renderAfresh(), "after the caster moved");

    stage.place(outsider, {31.f, 0.f, 30.f});
    stage.render();
    check(stage.counts().mapsReused == 1, "moved outside the cone");

    stage.place(outsider, {-0.9f, 0.4f, 0.4f});
    checkSameImage(stage.render(), stage.renderAfresh(), "a caster came in");
    check(stage.counts().mapsDrawn == 1);

    stage.place(outsider, {30.f, 0.f, 30.f});
    auto gone = stage.render();
    check(stage.counts().mapsDrawn == 1);
    checkSameImage(gone, stage.renderAfresh(), "and left");
};

auto tFollowsVanishing =
    test("ShadowReuse/aCasterThatVanishesAndReturnsRefreshesItsMaps") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto blinker = addCube(model, {-0.3f, 0.3f, -0.9f});
    auto stage = ShadowStage {model};

    auto scaleTo = [&](float scale)
    {
        stage.place(blinker, {-0.3f, 0.3f, -0.9f}, scale);
        return stage.render();
    };

    auto shown = scaleTo(1.f);
    check(stage.counts().mapsDrawn == everyMap);

    auto hidden = scaleTo(1e-4f);
    check(stage.counts().mapsDrawn > 0, "the maps that held it");
    check(imagesDiffer(hidden, shown));
    checkSameImage(hidden, stage.renderAfresh(), "vanished");

    scaleTo(5e-5f);
    check(stage.counts().mapsReused == everyMap, "still nothing to draw");

    auto returned = scaleTo(1.f);
    check(stage.counts().mapsDrawn > 0, "the maps it came back to");
    checkSameImage(returned, shown, "returned");

    stage.view.options.shadows.cullCasters = false;
    stage.view.options.shadows.reuseMaps = false;
    scaleTo(1.f);
    auto shownDraws = stage.counts().draws;
    scaleTo(1e-4f);
    check(stage.counts().draws == shownDraws - everyMap, "in no map at all");
};

auto tFollowsLights = test("ShadowReuse/lightsAndSettingsDrawTheirMapsAgain") = []
{
    if (!drawsLargeShaders())
        return;

    auto stage = ShadowStage {spreadCasters()};
    stage.render();

    auto lights = oneLightOfEachKind();
    lights[2].position.x += 0.4f;
    replaceLights(stage.view.gpuModel, lights);
    auto moved = stage.render();
    check(stage.counts().mapsDrawn == 1, "only the spot light moved");
    checkSameImage(moved, stage.renderAfresh(), "the spot light moved");

    lights[1].position.y -= 0.3f;
    replaceLights(stage.view.gpuModel, lights);
    moved = stage.render();
    check(stage.counts().mapsDrawn == cubeFaceCount, "only the point light moved");
    checkSameImage(moved, stage.renderAfresh(), "the point light moved");

    stage.view.options.shadows.spotMapSize = 256;
    auto resized = stage.render();
    check(stage.counts().mapsDrawn == 1, "a new size");
    checkSameImage(resized, stage.renderAfresh(), "resized");

    stage.view.options.shadows.depthBiasSlope = 6.f;
    auto biased = stage.render();
    check(stage.counts().mapsDrawn == everyMap, "a new bias");
    checkSameImage(biased, stage.renderAfresh(), "biased");

    stage.view.gpuModel = GpuModel::upload(makeGroundAndCube());
    replaceLights(stage.view.gpuModel, lights);
    auto swapped = stage.render();
    check(stage.counts().mapsDrawn == everyMap, "another model");
    checkSameImage(swapped, stage.renderAfresh(), "another model");
};

auto tFarCascades = test("ShadowReuse/farCascadesTakeTurnsWhereAsked") = []
{
    if (!drawsLargeShaders())
        return;

    auto stage = ShadowStage {spreadCasters()};
    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.2f, 0.3f})});
    stage.view.options.shadows.farCascadeInterval = 2;

    stage.render();

    for (int frame = 0; frame < 4; ++frame)
        check(stage.drawAfterStep({0.01f, 0.f, 0.f}) == 3,
              "two near cascades and one far one");

    check(stage.drawAfterStep({6.f, 0.f, 0.f}) == maxShadowCascades,
          "too far to keep any");

    auto lights = Vector<PunctualLight> {makeSunLight({1.f, -1.4f, 0.3f})};
    replaceLights(stage.view.gpuModel, lights);
    check(stage.drawAfterStep({}) == maxShadowCascades, "the sun moved");
};

auto tStillCascades = test("ShadowReuse/onlyWhatChangesACascadeDrawsIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto mover = addCube(model, {0.f, 0.f, -1.1f});
    auto outsider = addCube(model, {20.f, 0.f, 20.f});
    auto stage = ShadowStage {model};
    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.2f, 0.3f})});

    auto first = stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades);
    checkSameImage(stage.render(), first, "a still scene");
    check(stage.counts().mapsDrawn == 0
          && stage.counts().mapsReused == maxShadowCascades);

    stage.place(outsider, {20.f, 0.5f, 20.f});
    stage.render();
    check(stage.counts().mapsDrawn == 0, "moved outside every cascade");

    stage.place(mover, {-0.3f, 0.3f, -0.9f});
    auto moved = stage.render();
    check(stage.counts().mapsDrawn > 0 && stage.counts().mapsReused > 0,
          "only the cascades that reach the caster");
    checkSameImage(moved, stage.renderAfresh(), "the caster moved");

    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.21f, 0.3f})});
    auto turned = stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "the sun moved");
    checkSameImage(turned, stage.renderAfresh(), "the sun moved");

    check(stage.drawAfterStep({0.01f, 0.f, 0.f}) == maxShadowCascades,
          "with no margin every step fits them again");
};

auto tCascadeMargin = test("ShadowReuse/aMarginKeepsCascadesAsTheCameraMoves") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeGroundAndCube();
    auto mover = addCube(model, {0.f, 0.f, -1.1f});
    addCube(model, {20.f, 0.f, 20.f});
    auto stage = ShadowStage {model};
    auto& shadows = stage.view.options.shadows;
    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.2f, 0.3f})});

    stage.render();
    auto texel = stage.view.renderer.shadowFrame().cascades[1].texelWorldSize;
    shadows.cascadeMargin = 0.2f;
    stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "a new margin");
    auto widened = stage.view.renderer.shadowFrame().cascades[1].texelWorldSize;
    check(std::abs(widened - texel * 1.2f) < texel * 1e-3f);

    for (int frame = 0; frame < 3; ++frame)
        check(stage.drawAfterStep({0.002f, 0.f, 0.f}) == 0, "a small step");

    auto change = brightnessChange(stage.renderByAnother(), stage.render(), 0.05f);
    check(change.darkened < 0.001f,
          eacp::Strings::format("{:.3f}% darker than fitted anew",
                                change.darkened * 100.f));

    auto drawn = stage.drawAfterStep({0.4f, 0.f, 0.f});
    check(drawn > 0 && drawn < maxShadowCascades,
          "past the near cascades' margin, not the far ones'");

    check(stage.drawAfterStep({12.f, 0.f, 0.f}) == maxShadowCascades);
    checkSameImage(stage.render(), stage.renderByAnother(), "fitted anew");

    check(stage.drawAfterStep({-12.4f, 0.f, 0.f}) == maxShadowCascades, "and back");
    stage.place(mover, {-0.3f, 0.3f, -0.9f});
    auto moved = stage.render();
    check(stage.counts().mapsDrawn > 0, "a caster moved");
    checkSameImage(moved, stage.renderByAnother(), "a caster moved");

    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.201f, 0.3f})});
    auto turned = stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "the sun moved");
    checkSameImage(turned, stage.renderByAnother(), "the sun moved");

    shadows.directionalMapSize = 512;
    auto resized = stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "a new size");
    checkSameImage(resized, stage.renderByAnother(), "resized");

    stage.view.gpuModel = GpuModel::upload(model);
    replaceLights(stage.view.gpuModel, {makeSunLight({1.f, -1.201f, 0.3f})});
    stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "loaded again");

    stage.view.renderer.resetTemporalHistory();
    stage.render();
    check(stage.counts().mapsDrawn == maxShadowCascades, "after a cut");
};
