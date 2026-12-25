#include "GoldenImages.h"
#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using eacp::GPU::Frame;
using eacp::GPU::GPUView;
using eacp::Graphics::Image;

namespace ScenePassTests
{
namespace
{
constexpr auto scenePassViewSize = 256;

struct LayeredView final : GPUView
{
    LayeredView(const Model& model, const Vector<PunctualLight>& lights)
        : gpuModel(GpuModel::upload(model))
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, scenePassViewSize, scenePassViewSize});
        camera.yaw = 0.5f;
        camera.pitch = 0.3f;
        camera.distance = 5.f;
        options.sampleCount = 1;
        options.shadows.enabled = true;
        replaceLights(gpuModel, lights);
        gpuModel.usesDefaultLightRig = false;
    }

    void render(Frame& frame) override
    {
        renderer.render(frame, gpuModel, camera, options);
    }

    GpuModel gpuModel;
    OrbitCamera camera;
    RenderOptions options;
    Renderer renderer;
};

int addMaterial(Model& model, const Vec4& colour, AlphaMode alphaMode)
{
    auto material = Material {};
    material.baseColourFactor = colour;
    material.metallicFactor = 0.f;
    material.alphaMode = alphaMode;
    material.doubleSided = true;
    model.materials.add(material);
    return static_cast<int>(model.materials.size()) - 1;
}

// Its opacity runs from 0 to 1 across it, so a mask cuts half of it away.
void addWall(Model& model, float z, float tilt, int material)
{
    auto primitive = Primitive {};
    primitive.materialIndex = material;
    appendParallelogram(
        primitive, {-1.5f, -1.5f, z}, {3.f, 0.f, tilt}, {0.f, 3.f, 0.f});

    for (auto& vertex: primitive.vertices)
        vertex.colour.w = vertex.position.x > 0.f ? 1.f : 0.f;

    auto& mesh = model.meshes.emplace_back();
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(std::move(primitive));

    auto& node = model.nodes.emplace_back();
    node.meshIndex = static_cast<int>(model.meshes.size()) - 1;
    model.scenes[0].roots.add(static_cast<int>(model.nodes.size()) - 1);
}

// Walls behind walls, crossing and half cut away, so most pixels hold several
// surfaces; with glass, a thick pane stands in the middle of them.
Model wallsBehindWalls(bool withGlass)
{
    auto model = Model {};
    model.scenes.emplace_back();
    model.defaultScene = 0;

    auto solid = addMaterial(model, {0.7f, 0.3f, 0.2f, 1.f}, AlphaMode::Opaque);
    auto cut = addMaterial(model, {0.2f, 0.7f, 0.3f, 1.f}, AlphaMode::Mask);
    auto otherCut = addMaterial(model, {0.3f, 0.3f, 0.8f, 1.f}, AlphaMode::Mask);
    auto glass = addMaterial(model, {0.8f, 1.f, 0.9f, 1.f}, AlphaMode::Opaque);
    model.materials[glass].transmission = TransmissionLayer {.factor = 1.f};
    model.materials[glass].volume = VolumeLayer {.thicknessFactor = 0.2f};
    model.materials[glass].roughnessFactor = 0.1f;

    addWall(model, -1.5f, 0.f, solid);
    addWall(model, -0.8f, 1.2f, cut);
    addWall(model, -0.6f, -0.4f, solid);
    addWall(model, 0.6f, -0.9f, otherCut);
    addWall(model, 0.9f, 0.3f, cut);

    if (withGlass)
        addWall(model, 0.2f, 0.f, glass);

    return model;
}

PunctualLight pointLight(const Vec3& position, float intensity)
{
    auto light = PunctualLight {};
    light.type = LightType::Point;
    light.position = position;
    light.intensity = intensity;
    return light;
}

Vector<PunctualLight> nearAndFarLights()
{
    return {pointLight({1.f, 2.f, 3.f}, 30.f),
            pointLight({-2.f, 1.f, 2.5f}, 15.f),
            pointLight({40.f, 5.f, 30.f}, 2.f)};
}

void checkSameImage(const Image& actual,
                    const Image& expected,
                    int allowedError,
                    std::string_view what)
{
    auto comparison = compareImages(actual, expected, allowedError);
    check(comparison.sizesMatch, std::string {what});
    check(comparison.maxError <= allowedError,
          std::string {what} + ": " + comparison.describe());
}

void checkPrimingKeepsTheImage(bool withGlass, bool focuses)
{
    auto drawn = [&](bool gBuffer, bool primed)
    {
        auto view = LayeredView {wallsBehindWalls(withGlass), nearAndFarLights()};
        view.options.gBuffer = gBuffer;
        view.options.primeSceneDepth = primed;
        view.options.depthOfField.enabled = focuses;
        return view.renderToImage(1.f);
    };

    auto primed = drawn(true, true);
    checkSameImage(primed, drawn(true, false), 1, "with a G-buffer");

    if (!focuses)
        checkSameImage(primed, drawn(false, true), 1, "without a G-buffer");
}

auto tPrimedWalls = test("ScenePass/primedDepthDrawsTheSameImage") = []
{
    if (drawsLargeShaders())
        checkPrimingKeepsTheImage(false, false);
};

auto tPrimedGlass = test("ScenePass/primedDepthKeepsWhatIsBehindGlass") = []
{
    if (!drawsLargeShaders())
        return;

    checkPrimingKeepsTheImage(true, false);
    checkPrimingKeepsTheImage(true, true);
};

auto tPrimedJitter = test("ScenePass/primedDepthFollowsTheJitter") = []
{
    if (!drawsLargeShaders())
        return;

    auto drawn = [](bool primed)
    {
        auto view = LayeredView {wallsBehindWalls(true), nearAndFarLights()};
        view.options.temporalAntialiasing.enabled = true;
        view.options.primeSceneDepth = primed;
        auto image = Image {};

        for (int frame = 0; frame < 6; ++frame)
            image = view.renderToImage(1.f);

        return image;
    };

    checkSameImage(drawn(true), drawn(false), 1, "six jittered frames");
};

auto tPrimingProjections = test("ScenePass/primingNeedsAPerspectiveProjection") = []
{
    using Blocks::DepthPriming;
    check(DepthPriming::worksWith(Mat4::perspective(1.5f, 0.9f, 0.05f, 100.f)));
    check(!DepthPriming::worksWith(
        Mat4::orthographic(-1.f, 1.f, -1.f, 1.f, 0.f, 10.f)));
    check(!DepthPriming::worksWith(
        Mat4::perspectiveReversedZ(1.5f, 0.9f, 0.05f, 100.f)));
};

auto tLightCutoff = test("ScenePass/lightCutoffBarelyChangesTheImage") = []
{
    if (!drawsLargeShaders())
        return;

    auto drawn = [](float cutoff)
    {
        auto view = LayeredView {wallsBehindWalls(false), nearAndFarLights()};
        view.options.lightCutoff = cutoff;
        return view.renderToImage(1.f);
    };

    auto uncut = drawn(0.f);
    checkSameImage(drawn(0.02f), uncut, 4, "a small cutoff");

    auto dimmed = compareImages(drawn(2.f), uncut, 24);
    check(dimmed.meanError > 1.f, "a large one is seen: " + dimmed.describe());
};

auto tSurfaceMarks = test("ScenePass/surfaceMarksDarkenWhatTheyLieOn") = []
{
    if (!drawsLargeShaders())
        return;

    auto drawn = [](std::optional<float> depth, bool temporal)
    {
        auto view = LayeredView {wallsBehindWalls(false), nearAndFarLights()};
        view.options.temporalAntialiasing.enabled = temporal;
        auto mesh = Blocks::SurfaceMarkMesh {};

        if (depth.has_value())
        {
            const Blocks::SurfaceMarkPoint points[] = {
                {{0.f, -1.f, *depth}, {-1.f, 0.f, 0.f}},
                {{0.f, 1.f, *depth}, {-1.f, 0.f, 0.f}}};
            mesh.addStrip({points, 2});
        }

        auto marks = Blocks::SurfaceMarks {std::move(mesh)};
        marks.setTime(1.0);
        view.options.surfaceMarks = &marks;
        return view.renderToImage(1.f);
    };

    for (auto temporal: {false, true})
    {
        auto bare = drawn({}, temporal);
        check(compareImages(drawn(1.6f, temporal), bare, 24).meanError > 2.f,
              "in front they are seen");
        checkSameImage(drawn(-3.f, temporal), bare, 1, "behind walls mostly not");
    }
};

auto tLightsEnd = test("ScenePass/aLightEndsAtItsCutoff") = []
{
    if (!drawsLargeShaders())
        return;

    auto drawn = [](const Vector<PunctualLight>& lights, float cutoff)
    {
        auto view = LayeredView {wallsBehindWalls(false), lights};
        view.options.lightCutoff = cutoff;
        view.options.environmentIntensity = 0.f;
        return view.renderToImage(1.f);
    };

    auto beyondReach = Vector<PunctualLight> {pointLight({0.f, 0.f, 20.f}, 100.f)};
    checkSameImage(
        drawn(beyondReach, 0.5f), drawn({}, 0.f), 0, "past where it ends");
    check(compareImages(drawn(beyondReach, 0.f), drawn({}, 0.f), 24).meanError > 1.f,
          "without a cutoff it reaches");
};
} // namespace
} // namespace ScenePassTests
