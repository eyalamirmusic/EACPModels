#include "LargeShaderDevice.h"

#include <EACPModels/EACPModels.h>
#include <EACPModels/Lighting/Directions.h>
#include <EACPModels/Procedural/Quads.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <utility>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;

namespace ReflectionProbeTests
{
namespace
{
constexpr auto roomHalfSize = 2.f;
constexpr auto roomCentre = Vec3 {3.f, 1.f, -2.f};
constexpr auto markUv = Vec2 {0.25f, 0.3f};
constexpr auto markColour = Vec3 {0.9f, 0.95f, 1.f};
constexpr auto markMaterial = cubeFaceCount;
constexpr auto probeSize = 32;

Vec3 wallColour(int face)
{
    constexpr auto colours = Array<Vec3, cubeFaceCount> {Vec3 {0.8f, 0.1f, 0.1f},
                                                         Vec3 {0.1f, 0.7f, 0.1f},
                                                         Vec3 {0.1f, 0.2f, 0.9f},
                                                         Vec3 {0.7f, 0.6f, 0.1f},
                                                         Vec3 {0.6f, 0.1f, 0.7f},
                                                         Vec3 {0.1f, 0.6f, 0.6f}};
    return colours[face];
}

Material unlitMaterial(const Vec3& colour)
{
    auto material = Material {};
    material.baseColourFactor = {colour.x, colour.y, colour.z, 1.f};
    material.unlit = true;
    return material;
}

Material glowingMaterial(const Vec3& radiance)
{
    auto material = Material {};
    material.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    material.metallicFactor = 0.f;
    material.emissiveFactor = radiance;
    return material;
}

// A single-sided square facing the room's middle, over the face's uv from
// centre - halfExtent to centre + halfExtent.
Primitive facingSquare(
    int face, const Vec2& centre, float halfExtent, float distance, int material)
{
    auto at = [&](float u, float v)
    { return roomCentre + cubeFaceDirection(face, {u, v}) * distance; };

    auto left = centre.x - halfExtent;
    auto right = centre.x + halfExtent;
    auto top = centre.y - halfExtent;
    auto bottom = centre.y + halfExtent;
    auto origin = at(right, bottom);

    auto primitive = Primitive {};
    primitive.materialIndex = material;
    appendParallelogram(
        primitive, origin, at(left, bottom) - origin, at(right, top) - origin);
    return primitive;
}

// Six walls, each with a mark up and to the left of its middle as its cube
// face shows it.
Model makeRoom()
{
    auto model = Model {};
    auto mesh = Mesh {};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        model.materials.add(unlitMaterial(wallColour(face)));
        mesh.primitives.add(
            facingSquare(face, {0.5f, 0.5f}, 0.5f, roomHalfSize, face));
        mesh.primitives.add(
            facingSquare(face, markUv, 0.12f, roomHalfSize * 0.9f, markMaterial));
    }

    model.materials.add(unlitMaterial(markColour));

    for (const auto& primitive: mesh.primitives)
        mesh.bounds.include(primitive.bounds);

    model.meshes.add(mesh);
    model.bounds = mesh.bounds;

    auto node = Node {};
    node.meshIndex = 0;
    model.nodes.add(node);
    return model;
}

SceneCamera roomCamera()
{
    return cameraLookingAt(roomCentre + Vec3 {0.6f, 0.2f, 1.f},
                           roomCentre + Vec3 {-1.f, -0.3f, -1.f},
                           1.f,
                           0.05f,
                           50.f);
}

ReflectionProbeSettings roomProbe()
{
    return {.position = roomCentre,
            .roomBounds = makeRoom().bounds,
            .size = probeSize,
            .levels = 4};
}

RenderOptions plainOptions(int sampleCount = 1)
{
    auto options = RenderOptions {};
    options.sampleCount = sampleCount;
    options.tonemapper = Tonemapper::Clamp;
    return options;
}

struct ProbedView
{
    explicit ProbedView(const Model& model,
                        const RenderOptions& options = plainOptions(),
                        const SceneCamera& camera = roomCamera())
        : view(GpuModel::upload(model), camera, options)
    {
    }

    Graphics::Image draw() { return view.renderImage(48, 48); }

    const ReflectionProbe* probe() const { return view.renderer.reflectionProbe(); }

    int captureCount() const
    {
        return probe() != nullptr ? probe()->captureCount() : 0;
    }

    ModelImageView view;
};

struct CubeFace
{
    CubeFace(const GPU::Texture& cube, int face)
        : size(cube.width())
    {
        texels.resize(size * size * 4);
        cube.readSubresource(GPU::TextureRegion::wholeLevel(0, face), texels.data());
    }

    Vec3 at(const Vec2& uv) const
    {
        auto x = std::clamp(static_cast<int>(uv.x * size), 0, size - 1);
        auto y = std::clamp(static_cast<int>(uv.y * size), 0, size - 1);
        auto index = (y * size + x) * 4;
        return {GPU::halfToFloat(texels[index]),
                GPU::halfToFloat(texels[index + 1]),
                GPU::halfToFloat(texels[index + 2])};
    }

    int size;
    Vector<std::uint16_t> texels;
};

void checkColour(const Vec3& actual, const Vec3& expected, std::string_view what)
{
    auto difference = actual - expected;
    auto furthest = std::max(
        {std::abs(difference.x), std::abs(difference.y), std::abs(difference.z)});
    check(furthest <= 0.02f * std::max(1.f, length(expected)),
          eacp::Strings::format("{}: ({:.3f}, {:.3f}, {:.3f}), not "
                                "({:.3f}, {:.3f}, {:.3f})",
                                what,
                                actual.x,
                                actual.y,
                                actual.z,
                                expected.x,
                                expected.y,
                                expected.z));
}

void checkRoomFaces(const ReflectionProbe& probe)
{
    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto drawn = CubeFace {probe.specularCube(), face};
        auto wall = wallColour(face);
        auto name = [&](std::string_view part)
        { return eacp::Strings::format("face {} {}", face, part); };

        checkColour(drawn.at({0.5f, 0.5f}), wall, name("middle"));
        checkColour(drawn.at(markUv), markColour, name("mark"));
        checkColour(drawn.at({1.f - markUv.x, markUv.y}),
                    wall,
                    name("across from the mark"));
        checkColour(
            drawn.at({markUv.x, 1.f - markUv.y}), wall, name("below the mark"));
        checkColour(drawn.at({0.01f, 0.01f}), wall, name("top left corner"));
        checkColour(drawn.at({0.99f, 0.99f}), wall, name("bottom right corner"));
    }
}

bool areSameImage(const Graphics::Image& a, const Graphics::Image& b)
{
    auto comparison = compareImages(a, b, 0);
    return comparison.sizesMatch && comparison.maxError == 0;
}

RenderOptions sunlitOptions()
{
    auto options = plainOptions();
    options.environmentIntensity = 0.1f;
    options.shadows.enabled = true;
    options.shadows.directionalMapSize = 1024;
    return options;
}

Vec3 radianceTowards(const ReflectionProbe& probe, const Vec3& point)
{
    constexpr auto down = 3;
    auto basis = cubeFaceBasis(down);
    auto towards = point - probe.getSettings().position;
    auto depth = dot(towards, basis.forward);
    auto uv = Vec2 {0.5f + 0.5f * dot(towards, basis.right) / depth,
                    0.5f + 0.5f * dot(towards, basis.down) / depth};
    return CubeFace {probe.specularCube(), down}.at(uv);
}

void checkCapturesCubeShadow(const Model& model, float cubeZ)
{
    auto lookingAway =
        cameraLookingAt({3.f, 1.f, 0.f}, {9.f, 1.f, 0.f}, 0.8f, 0.05f, 50.f);
    auto scene = ProbedView {model, sunlitOptions(), lookingAway};
    replaceLights(scene.view.gpuModel, {makeSunLight({1.f, -1.f, 0.f})});
    scene.view.renderer.setReflectionProbe(
        {.position = {1.f, 1.2f, cubeZ}, .size = 64, .levels = 4});
    scene.draw();
    check(scene.probe() != nullptr);

    if (scene.probe() == nullptr)
        return;

    auto shaded = radianceTowards(*scene.probe(), {0.8f, 0.f, cubeZ});
    auto lit = radianceTowards(*scene.probe(), {1.7f, 0.f, cubeZ});
    check(shaded.x < lit.x * 0.5f,
          eacp::Strings::format(
              "{:.3f} in the cube's shadow, {:.3f} out of it", shaded.x, lit.x));
}

constexpr auto rightWall = 0;
constexpr auto ceiling = 2;
constexpr auto floorFace = 3;
constexpr auto nearWall = 4;
constexpr auto farWall = 5;

Material mirrorMaterial(float roughness = 0.f)
{
    auto material = Material {};
    material.baseColourFactor = {1.f, 1.f, 1.f, 1.f};
    material.metallicFactor = 1.f;
    material.roughnessFactor = roughness;
    return material;
}

// The room without its marks, one of its walls of another material.
Model makeRoomWithWall(int wall, const Material& material)
{
    auto model = Model {};
    auto mesh = Mesh {};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        model.materials.add(face == wall ? material
                                         : unlitMaterial(wallColour(face)));
        auto primitive = facingSquare(face, {0.5f, 0.5f}, 0.5f, roomHalfSize, face);
        mesh.bounds.include(primitive.bounds);
        mesh.primitives.add(primitive);
    }

    model.meshes.add(mesh);
    model.bounds = mesh.bounds;

    auto node = Node {};
    node.meshIndex = 0;
    model.nodes.add(node);
    return model;
}

// The camera sees the edge between the far and the right wall in the floor,
// well off the room's middle, where the reflected rays themselves run far more
// towards the far wall than the right one.
constexpr auto mirrorEye = roomCentre + Vec3 {1.f, -1.f, 1.5f};
constexpr auto beyondEdge = roomCentre + Vec3 {1.75f, -1.5f, -2.f};
constexpr auto beforeEdge = roomCentre + Vec3 {2.f, -1.5f, -1.75f};

// Where the floor shows the eye a point above it.
Vec3 seenInFloor(const Vec3& point)
{
    auto floorHeight = roomCentre.y - roomHalfSize;
    auto eyeHeight = mirrorEye.y - floorHeight;
    auto pointHeight = point.y - floorHeight;
    auto share = eyeHeight / (eyeHeight + pointHeight);
    auto place = mirrorEye + (point - mirrorEye) * share;
    return {place.x, floorHeight, place.z};
}

SceneCamera mirrorCamera()
{
    return cameraLookingAt(mirrorEye,
                           (seenInFloor(beyondEdge) + seenInFloor(beforeEdge))
                               * 0.5f,
                           0.9f,
                           0.05f,
                           50.f);
}

ReflectionProbeSettings mirrorProbe()
{
    auto settings = roomProbe();
    settings.size = 64;
    settings.levels = 6;
    return settings;
}

ReflectionProbeSettings unprojectedProbe()
{
    auto settings = mirrorProbe();
    settings.roomBounds = {};
    return settings;
}

Graphics::Color displayed(const Vec3& radiance)
{
    auto encode = [](float value) { return std::pow(value, 1.f / 2.2f); };
    return {encode(radiance.x), encode(radiance.y), encode(radiance.z), 1.f};
}

struct EdgeColours
{
    Graphics::Color beyond;
    Graphics::Color before;

    float contrast() const { return rgbDistance(beyond, before); }
};

struct MirrorView
{
    MirrorView(const Material& floor,
               const ReflectionProbeSettings& settings,
               const RenderOptions& options = plainOptions())
        : scene(makeRoomWithWall(floorFace, floor), options, mirrorCamera())
    {
        scene.view.renderer.setReflectionProbe(settings);
    }

    Graphics::Image draw() { return scene.view.renderImage(96, 96); }

    EdgeColours edge()
    {
        auto image = draw();
        auto viewProjection = mirrorCamera().viewProjection(1.f);
        return {pixelAt(image, viewProjection, seenInFloor(beyondEdge)),
                pixelAt(image, viewProjection, seenInFloor(beforeEdge))};
    }

    ProbedView scene;
};

void checkShowsWall(const Graphics::Color& actual, int wall, std::string_view what)
{
    auto expected = displayed(wallColour(wall));
    check(isNearRgb(actual, expected, 0.08f),
          eacp::Strings::format("{}: ({:.3f}, {:.3f}, {:.3f}), not wall {}'s "
                                "({:.3f}, {:.3f}, {:.3f})",
                                what,
                                actual.r,
                                actual.g,
                                actual.b,
                                wall,
                                expected.r,
                                expected.g,
                                expected.b));
}

float darkestPixel(const Graphics::Image& image)
{
    auto darkest = 1.f;

    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            darkest = std::min(darkest, brightness(image.at(x, y)));

    return darkest;
}

Model withoutSpecular(Model model)
{
    for (auto& material: model.materials)
        material.specular = SpecularLayer {.factor = 0.f};

    return model;
}
} // namespace
} // namespace ReflectionProbeTests

using namespace ReflectionProbeTests;

auto tProbeFaceCameras =
    test("ReflectionProbe/faceCamerasLookThroughTheirFaces") = []
{
    auto settings = roomProbe();

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto camera = probeFaceCamera(settings, face);
        auto point = roomCentre + cubeFaceDirection(face, markUv) * 1.5f;
        auto seen = transformPoint(camera.viewProjection(1.f), point);
        check(std::abs(seen.x - (1.f - 2.f * markUv.x)) < 1e-4f, "mirrored across");
        check(std::abs(seen.y - (1.f - 2.f * markUv.y)) < 1e-4f, "upright");
    }
};

auto tProbeFaces = test("ReflectionProbe/facesShowTheRoomTheRightWayRound") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto sampleCount: {1, 4})
    {
        auto scene = ProbedView {makeRoom(), plainOptions(sampleCount)};
        scene.view.renderer.setReflectionProbe(roomProbe());
        check(scene.probe() == nullptr, "nothing is captured before a frame");
        check(scene.draw().isValid());
        check(scene.probe() != nullptr);

        if (scene.probe() == nullptr)
            return;

        check(scene.probe()->getSettings() == roomProbe());
        check(scene.probe()->maxLevel() == 3.f);
        checkRoomFaces(*scene.probe());
    }
};

auto tProbeCapturesOnce = test("ReflectionProbe/capturesOnRequestAlone") = []
{
    if (!drawsLargeShaders())
        return;

    auto scene = ProbedView {makeRoom()};
    auto& renderer = scene.view.renderer;
    renderer.setReflectionProbe(roomProbe());
    scene.draw();
    check(scene.captureCount() == 1);

    if (scene.probe() == nullptr)
        return;

    check(scene.probe()->holdsCaptureTargets());
    scene.view.gpuModel.materials[0].baseColourFactor = {0.2f, 0.3f, 0.4f, 1.f};

    for (int frame = 0; frame < 3; ++frame)
    {
        scene.draw();
        check(scene.captureCount() == 1, "a later frame captures nothing");
        check(!scene.probe()->holdsCaptureTargets());
    }

    renderer.setReflectionProbe(roomProbe());
    scene.draw();
    check(scene.captureCount() == 1, "the same settings change nothing");
    checkColour(CubeFace(scene.probe()->specularCube(), 0).at({0.5f, 0.5f}),
                wallColour(0),
                "the first capture");

    auto programs = renderer.describePrecompilation().size();
    renderer.recaptureReflectionProbe();
    scene.draw();
    check(scene.captureCount() == 2, "one capture for one request");
    check(renderer.describePrecompilation().size() == programs,
          "a second capture prepares no pipeline");
    checkColour(CubeFace(scene.probe()->specularCube(), 0).at({0.5f, 0.5f}),
                {0.2f, 0.3f, 0.4f},
                "the second capture");

    scene.draw();
    check(scene.captureCount() == 2);

    scene.view.gpuModel = GpuModel::upload(makeRoom());
    scene.draw();
    check(scene.captureCount() == 3, "a reloaded model is captured again");
    checkRoomFaces(*scene.probe());

    renderer.clearReflectionProbe();
    scene.draw();
    check(scene.probe() == nullptr);
};

auto tProbeWaits = test("ReflectionProbe/isCapturedOnceAFrameWantsIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto scene = ProbedView {makeRoom()};
    auto& wanted = scene.view.options.reflectionProbe;
    scene.view.renderer.setReflectionProbe(roomProbe());

    wanted = false;
    scene.draw();
    check(scene.captureCount() == 0);

    wanted = true;
    scene.draw();
    check(scene.captureCount() == 1);

    wanted = false;
    scene.draw();
    wanted = true;
    scene.draw();
    check(scene.captureCount() == 1, "a frame without it keeps the capture");
};

auto tProbeLeavesPicture = test("ReflectionProbe/leavesThePictureAsItWas") = []
{
    if (!drawsLargeShaders())
        return;

    auto options = sunlitOptions();
    options.sampleCount = 4;
    options.lumaWeightedResolve = true;

    auto jittered = sunlitOptions();
    jittered.temporalAntialiasing.enabled = true;

    for (const auto& asked: {options, jittered})
    {
        auto camera =
            cameraLookingAt({1.5f, 2.5f, 2.5f}, {0.f, 0.3f, 0.f}, 0.9f, 0.05f, 50.f);
        auto model = withoutSpecular(makeGroundAndCube());
        auto plain = ProbedView {model, asked, camera};
        auto probed = ProbedView {model, asked, camera};
        auto sun = Vector<PunctualLight> {makeSunLight({1.f, -1.2f, 0.3f})};
        replaceLights(plain.view.gpuModel, sun);
        replaceLights(probed.view.gpuModel, sun);
        probed.view.renderer.setReflectionProbe(
            {.position = {1.f, 1.2f, 0.f}, .size = probeSize, .levels = 4});

        for (int frame = 0; frame < 3; ++frame)
            check(areSameImage(plain.draw(), probed.draw()),
                  eacp::Strings::format("frame {}", frame));

        check(plain.probe() == nullptr);
        check(probed.captureCount() == 1);
        check(plain.view.renderer.lastSceneDraws().draws
              == probed.view.renderer.lastSceneDraws().draws);
    }
};

auto tProbeEdge = test("ReflectionProbe/mirrorShowsTheEdgeWhereTheRoomHasIt") = []
{
    if (!drawsLargeShaders())
        return;

    auto projected = MirrorView {mirrorMaterial(), mirrorProbe()}.edge();
    checkShowsWall(projected.beyond, farWall, "beyond the edge");
    checkShowsWall(projected.before, rightWall, "before the edge");

    auto unprojected = MirrorView {mirrorMaterial(), unprojectedProbe()}.edge();
    checkShowsWall(unprojected.beyond, farWall, "unprojected, beyond the edge");
    checkShowsWall(unprojected.before, farWall, "unprojected, before the edge");
};

auto tProbeRadiance =
    test("ReflectionProbe/keepsItsRadianceUnderAnyEnvironment") = []
{
    if (!drawsLargeShaders())
        return;

    for (auto intensity: {0.1f, 3.f})
    {
        auto options = plainOptions();
        options.environmentIntensity = intensity;
        auto mirror = MirrorView {mirrorMaterial(), mirrorProbe(), options};
        mirror.scene.view.renderer.setEnvironment(EnvironmentLighting::neutral());
        auto edge = mirror.edge();
        checkShowsWall(edge.beyond, farWall, "beyond the edge");
        checkShowsWall(edge.before, rightWall, "before the edge");
    }
};

auto tProbeRoughness = test("ReflectionProbe/rougherSurfacesReadBlurrierLevels") = []
{
    if (!drawsLargeShaders())
        return;

    auto contrastAt = [](float roughness)
    {
        return MirrorView {mirrorMaterial(roughness), mirrorProbe()}
            .edge()
            .contrast();
    };

    auto smooth = contrastAt(0.f);
    auto satin = contrastAt(0.4f);
    auto rough = contrastAt(0.8f);
    check(satin < smooth * 0.9f && rough < satin * 0.7f,
          eacp::Strings::format(
              "{:.3f} smooth, {:.3f} satin, {:.3f} rough", smooth, satin, rough));
};

auto tProbeCoat = test("ReflectionProbe/clearcoatReflectsTheProjectedRoom") = []
{
    if (!drawsLargeShaders())
        return;

    auto coated = Material {};
    coated.baseColourFactor = {0.f, 0.f, 0.f, 1.f};
    coated.metallicFactor = 0.f;
    coated.specular = SpecularLayer {.factor = 0.f};
    coated.clearcoat = ClearcoatLayer {.factor = 1.f};

    auto options = plainOptions();
    auto coat = MirrorView {coated, mirrorProbe(), options};
    replaceLights(coat.scene.view.gpuModel, {});
    auto edge = coat.edge();
    check(edge.before.r > edge.before.g * 1.5f, "the red wall before the edge");
    check(edge.beyond.g > edge.beyond.r * 1.5f, "the teal wall beyond it");
};

auto tProbeStraight = test("ReflectionProbe/raysAlongTheWallsMeetTheOneAhead") = []
{
    if (!drawsLargeShaders())
        return;

    auto camera = cameraLookingAt(
        roomCentre, roomCentre + Vec3 {0.f, 0.f, -1.f}, 0.6f, 0.05f, 50.f);
    auto scene = ProbedView {
        makeRoomWithWall(farWall, mirrorMaterial()), plainOptions(), camera};
    scene.view.renderer.setReflectionProbe(mirrorProbe());

    constexpr auto oddSize = 33;
    auto image = scene.view.renderImage(oddSize, oddSize);
    checkShowsWall(
        image.at(oddSize / 2, oddSize / 2), nearWall, "straight back at the eye");
    check(darkestPixel(image) > 0.2f, "every pixel shows a wall");
};

auto tProbeOutside = test("ReflectionProbe/farOutsideTheBoundsReadsUnprojected") = []
{
    if (!drawsLargeShaders())
        return;

    auto cramped = mirrorProbe();
    cramped.roomBounds = {roomCentre - Vec3 {0.5f, 0.5f, 0.5f},
                          roomCentre + Vec3 {0.5f, 0.5f, 0.5f}};
    auto outside = MirrorView {mirrorMaterial(), cramped}.draw();
    auto unprojected = MirrorView {mirrorMaterial(), unprojectedProbe()}.draw();
    check(compareImages(outside, unprojected, 2).maxError <= 2, "far outside");

    auto shallow = mirrorProbe();
    shallow.roomBounds.minimum.y += 0.02f;
    auto edge = MirrorView {mirrorMaterial(), shallow}.edge();
    checkShowsWall(edge.beyond, farWall, "just outside, beyond the edge");
    checkShowsWall(edge.before, rightWall, "just outside, before the edge");
};

auto tProbeOwnCapture = test("ReflectionProbe/isNotInItsOwnCapture") = []
{
    if (!drawsLargeShaders())
        return;

    auto mirror = MirrorView {mirrorMaterial(), mirrorProbe()};
    auto floorInCube = [&]
    {
        mirror.draw();
        const auto* probe = mirror.scene.probe();
        check(probe != nullptr);
        return probe != nullptr
                   ? CubeFace(probe->specularCube(), floorFace).at({0.3f, 0.3f})
                   : Vec3 {};
    };

    auto first = floorInCube();
    mirror.scene.view.renderer.recaptureReflectionProbe();
    checkColour(floorInCube(), first, "the floor, captured again");
    check(mirror.scene.captureCount() == 2);
};

auto tProbeCleared = test("ReflectionProbe/clearedLeavesNoTrace") = []
{
    if (!drawsLargeShaders())
        return;

    auto never = MirrorView {mirrorMaterial(), mirrorProbe()};
    never.scene.view.renderer.clearReflectionProbe();
    auto plain = never.draw();

    auto cleared = MirrorView {mirrorMaterial(), mirrorProbe()};
    check(!areSameImage(cleared.draw(), plain), "the probe is reflected");
    cleared.scene.view.renderer.clearReflectionProbe();
    check(areSameImage(cleared.draw(), plain), "and then the environment again");
};

auto tProbeTraced = test("ReflectionProbe/tracedReflectionsGoOverIt") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto settleFrames = 6;
    auto options = plainOptions();
    options.rtReflections = true;

    auto settledEdge = [&](float roughness, const ReflectionProbeSettings& settings)
    {
        auto view = MirrorView {mirrorMaterial(roughness), settings, options};
        auto edge = EdgeColours {};

        for (int frame = 0; frame < settleFrames; ++frame)
            edge = view.edge();

        auto traced = view.scene.view.renderer.tracedLighting().result() != nullptr;
        return std::pair {edge, traced};
    };

    auto [mirrored, isTraced] = settledEdge(0.f, unprojectedProbe());

    if (!isTraced)
        return;

    check(mirrored.before.r > mirrored.before.g * 1.5f,
          "the rays find the wall the unprojected probe misses");

    auto rough = settledEdge(1.f, mirrorProbe()).first;
    auto untraced = MirrorView {mirrorMaterial(1.f), mirrorProbe()}.edge();
    check(isNearRgb(rough.before, untraced.before, 0.02f)
              && isNearRgb(rough.beyond, untraced.beyond, 0.02f),
          "what is too rough to trace shows the probe");
};

auto tProbeClamp = test("ReflectionProbe/clampsBrightRadianceKeepingItsHue") = []
{
    if (!drawsLargeShaders())
        return;

    auto model = makeRoom();
    model.materials[0] = glowingMaterial({40.f, 20.f, 10.f});
    auto options = plainOptions();
    options.environmentIntensity = 0.f;

    auto brightWallWith = [&](float clamp)
    {
        auto scene = ProbedView {model, options};
        replaceLights(scene.view.gpuModel, {});
        auto settings = roomProbe();
        settings.radianceClamp = clamp;
        scene.view.renderer.setReflectionProbe(settings);
        scene.draw();
        check(scene.probe() != nullptr);

        if (scene.probe() == nullptr)
            return Vec3 {};

        checkColour(CubeFace(scene.probe()->specularCube(), 1).at({0.5f, 0.5f}),
                    wallColour(1),
                    "a dim wall");
        return CubeFace(scene.probe()->specularCube(), 0).at({0.5f, 0.5f});
    };

    checkColour(brightWallWith(0.f), {40.f, 20.f, 10.f}, "without a limit");
    checkColour(brightWallWith(4.f), {4.f, 2.f, 1.f}, "limited to 4");
};

auto tProbeShadows = test("ReflectionProbe/shadowsReachBehindTheCamera") = []
{
    if (!drawsLargeShaders())
        return;

    checkCapturesCubeShadow(makeGroundAndCube(), 0.f);
};

auto tProbeFarShadows = test("ReflectionProbe/shadowsReachTheSceneFarEnd") = []
{
    if (!drawsLargeShaders())
        return;

    constexpr auto farEnd = -9.f;
    auto model = makeGroundAndCube();
    model.nodes[0].local.scale = {1.f, 1.f, 5.f};
    model.nodes[1].local.translation = {0.f, 0.f, farEnd};
    checkCapturesCubeShadow(model, farEnd);
};
