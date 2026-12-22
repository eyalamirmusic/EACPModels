#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace nano;
using namespace EACPModels;
using eacp::Maths::nearlyEqual;

namespace
{
bool nearVec3(const Vec3& a, const Vec3& b, float allowed = 1e-5f)
{
    return nearlyEqual(a.x, b.x, allowed) && nearlyEqual(a.y, b.y, allowed)
           && nearlyEqual(a.z, b.z, allowed);
}

Model modelWithScene()
{
    auto model = Model {};
    model.scenes.add(Scene {});
    model.defaultScene = 0;
    return model;
}

int addMeshNode(Model& model, const Vec3& translation)
{
    auto primitive = Primitive {};
    appendQuad(
        primitive,
        {{{-1.f, -1.f, 0.f}, {1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, 1.f, 0.f}}},
        {0.f, 0.f, 1.f});

    auto mesh = Mesh {};
    mesh.bounds = primitive.bounds;
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);

    auto node = Node {};
    node.name = "Quad";
    node.meshIndex = model.meshes.size() - 1;
    node.local.translation = translation;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
    return model.nodes.size() - 1;
}

int addCameraNode(Model& model, const Vec3& eye)
{
    auto camera = Camera {};
    camera.projection = Perspective {.verticalFov = 0.6f, .nearPlane = 0.1f};
    model.cameras.add(camera);

    auto node = Node {};
    node.name = "Camera";
    node.cameraIndex = model.cameras.size() - 1;
    node.local.translation = eye;
    model.nodes.add(node);
    model.scenes[0].roots.add(model.nodes.size() - 1);
    return model.nodes.size() - 1;
}

bool hasExtension(const Vector<std::string>& extensions, const std::string& wanted)
{
    for (const auto& extension: extensions)
        if (extension == wanted)
            return true;

    return false;
}
} // namespace

auto tMeshBounds = test("SceneBuilding/meshBoundsArePlacedByTheNode") = []
{
    auto model = modelWithScene();
    auto first = addMeshNode(model, {2.f, 0.f, 0.f});
    addMeshNode(model, {-3.f, 0.f, 5.f});
    auto camera = addCameraNode(model, {});
    auto worlds = worldMatrices(model);

    auto one = meshBounds(model, first, worlds);
    check(nearVec3(one.minimum, {1.f, -1.f, 0.f}));
    check(nearVec3(one.maximum, {3.f, 1.f, 0.f}));
    check(meshBounds(model, camera, worlds).empty());
    check(meshBounds(model, -1, worlds).empty());

    auto both = meshBoundsWithPrefix(model, "Qu", worlds);
    check(nearVec3(both.minimum, {-4.f, -1.f, 0.f}));
    check(nearVec3(both.maximum, {3.f, 1.f, 5.f}));
    check(meshBoundsWithPrefix(model, "Column", worlds).empty());

    auto& instances = model.nodes[first].instances;
    instances.add(TRS {{0.f, 0.f, -4.f}, {}, {1.f, 1.f, 1.f}});
    instances.add(TRS {{6.f, 0.f, 0.f}, {}, {-2.f, 1.f, 1.f}});

    auto every = meshBounds(model, first, worlds);
    check(nearVec3(every.minimum, {1.f, -1.f, -4.f}));
    check(nearVec3(every.maximum, {10.f, 1.f, 0.f}));
};

auto tCameraPath = test("CameraPath/passesItsStopsAndClosesSmoothly") = []
{
    auto path = CameraPath {};
    path.duration = 10.f;
    path.stops.add({1.f, {0.f, 0.f, 0.f}, {0.f, 0.f, -1.f}, {}, 0.6f});
    path.stops.add({4.f, {5.f, 0.f, 0.f}, {5.f, 1.f, -1.f}, {1.f, 0.f, 0.f}, 0.9f});
    path.stops.add({8.f, {5.f, 2.f, 5.f}, {0.f, 0.f, 0.f}, {}, 0.7f});

    for (const auto& stop: path.stops)
    {
        check(nearVec3(path.at(stop.seconds).eye, stop.eye, 1e-4f));
        check(nearVec3(path.at(stop.seconds + 30.f).target, stop.target, 1e-3f));
        check(nearVec3(path.at(stop.seconds - 20.f).focus, stop.focus, 1e-3f));
    }

    constexpr auto step = 1e-3f;

    for (auto seam: {0.f, 1.f, 4.f, 8.f, 10.f})
    {
        auto before = path.at(seam).eye - path.at(seam - step).eye;
        auto after = path.at(seam + step).eye - path.at(seam).eye;
        check(nearVec3(before, after, 2e-5f));
    }

    check(nearlyEqual(path.at(9.5f).seconds, 9.5f, 1e-4f));
    check(nearVec3(CameraPath {}.at(3.f).eye, {}));
};

auto tCameraLookingAt = test("CameraPath/cameraLooksAtItsTarget") = []
{
    auto camera = cameraLookingAt({1.f, 2.f, 3.f}, {1.f, 2.f, -4.f}, 0.8f);
    check(nearVec3(camera.forward(), {0.f, 0.f, -1.f}));
    check(nearlyEqual(depthOf(camera, {9.f, 9.f, -2.f}), 5.f, 1e-4f));

    auto down = cameraLookingAt({0.f, 5.f, 0.f}, {}, 0.8f);
    check(nearVec3(down.forward(), {0.f, -1.f, 0.f}));
};

auto tQuadCounts = test("Quads/appendQuadAddsTwoTrianglesAndBounds") = []
{
    auto primitive = Primitive {};
    appendQuad(
        primitive,
        {{{0.f, 0.f, 0.f}, {2.f, 0.f, 0.f}, {2.f, 1.f, 0.f}, {0.f, 1.f, 0.f}}},
        {0.f, 0.f, 1.f},
        {1.f, 0.f, 0.f, 1.f});
    appendQuad(
        primitive,
        {{{0.f, 0.f, 1.f}, {2.f, 0.f, 1.f}, {2.f, 1.f, 1.f}, {0.f, 1.f, 1.f}}},
        {0.f, 0.f, 1.f});

    check(primitive.vertices.size() == 8);
    check(primitive.indices.size() == 12);
    check(primitive.indices[6] == 4u && primitive.indices[11] == 7u);
    check(primitive.vertices[0].colour == Vec4 {1.f, 0.f, 0.f, 1.f});
    check(primitive.vertices[4].colour == Vec4 {1.f, 1.f, 1.f, 1.f});
    check(primitive.vertices[2].uv0 == Vec2 {1.f, 1.f});
    check(primitive.bounds.minimum == Vec3 {0.f, 0.f, 0.f});
    check(primitive.bounds.maximum == Vec3 {2.f, 1.f, 1.f});
};

auto tParallelogram = test("Quads/parallelogramFacesAcrossCrossUp") = []
{
    auto primitive = Primitive {};
    appendParallelogram(
        primitive, {0.f, 0.f, 0.f}, {2.f, 0.f, 0.f}, {0.f, 0.f, -3.f});

    check(primitive.vertices.size() == 4);
    check(nearVec3(primitive.vertices[0].normal, {0.f, 1.f, 0.f}));
    check(primitive.vertices[0].tangent == Vec4 {1.f, 0.f, 0.f, 1.f});
    check(primitive.vertices[2].position == Vec3 {2.f, 0.f, -3.f});
};

auto tColouredCube = test("FallbackModels/colouredCubeIsAUnitCube") = []
{
    auto model = makeColouredCube();

    check(model.meshes.size() == 1 && model.nodes.size() == 1);
    check(model.defaultScene == 0 && model.scenes[0].roots.size() == 1);
    check(model.meshes[0].primitives[0].vertices.size() == 24);
    check(model.meshes[0].primitives[0].indices.size() == 36);
    check(model.bounds.minimum == Vec3 {-0.5f, -0.5f, -0.5f});
    check(model.bounds.maximum == Vec3 {0.5f, 0.5f, 0.5f});
    check(sceneBounds(model) == model.bounds);
};

auto tSkinnedStrip = test("FallbackModels/skinnedStripHasAChainAndTwoClips") = []
{
    auto model = makeSkinnedStrip();

    check(model.skins.size() == 1);
    check(model.skins[0].joints.size() == 3);
    check(model.animations.size() == 2);
    check(model.animations[0].name == "Bend" && model.animations[1].name == "Wave");
    check(nearlyEqual(animationDuration(model.animations[0]), 2.f));
    check(nearlyEqual(animationDuration(model.animations[1]), 3.f));

    for (const auto& vertex: model.meshes[0].primitives[0].vertices)
        check(nearlyEqual(vertex.weights.x + vertex.weights.y, 1.f));

    auto bent = posedBounds(model, animatedPose(model, model.animations[0], 1.f));
    check(!(bent == posedBounds(model, restPose(model))));
};

auto tGroundAndCube = test("FallbackModels/groundAndCubeFloatsTheCube") = []
{
    auto both = makeGroundAndCube();
    auto groundOnly = makeGroundAndCube(false);

    check(both.meshes.size() == 2 && both.nodes.size() == 2);
    check(groundOnly.meshes.size() == 1);
    check(nearlyEqual(both.bounds.minimum.y, 0.f));
    check(nearlyEqual(both.bounds.maximum.y, 1.1f));
    check(nearlyEqual(groundOnly.bounds.maximum.x, 2.f));
};

auto tGallery = test("FallbackModels/extensionGalleryHasAColumnPerExtension") = []
{
    auto gallery = makeExtensionGallery({.steps = 3});

    check(gallery.nodes.size() == 3 * galleryColumnCount);
    check(gallery.materials.size() == gallery.nodes.size());
    check(extensionName(galleryColumn(0)) == "KHR_materials_emissive_strength");
    check(galleryColumn(99) == GalleryColumn::Flakes);
    check(gallery.materials[galleryColumnCount + 1].unlit);
};

auto tSweep = test("FallbackModels/extensionSweepLaysOneColumnAlongX") = []
{
    auto sweep = makeExtensionSweep(GalleryColumn::Sheen, {.steps = 4});

    check(sweep.nodes.size() == 4);
    check(sweep.materials.size() == 4);
    check(!sweep.materials[0].sheen
          || sweep.materials[0].sheen->colourFactor.x == 0.f);
    check(sweep.materials[3].sheen.has_value());
    check(sweep.nodes[0].local.translation.x < sweep.nodes[3].local.translation.x);
    check(sweep.nodes[0].local.translation.y == sweep.nodes[3].local.translation.y);

    auto columns = Array<GalleryColumn, 6> {GalleryColumn::Sheen,
                                            GalleryColumn::Anisotropy,
                                            GalleryColumn::Iridescence,
                                            GalleryColumn::Dispersion,
                                            GalleryColumn::DiffuseTransmission,
                                            GalleryColumn::Flakes};

    for (auto column: columns)
    {
        auto top = galleryMaterial(column, 1.f, 0.4f);
        auto layered = top.sheen || top.anisotropy || top.iridescence
                       || top.dispersion > 0.f || top.diffuseTransmission
                       || top.flakes;
        check(layered, std::string(extensionName(column)));
    }
};

auto tCentredOffset = test("FallbackModels/centredOffsetCentresTheSteps") = []
{
    check(nearlyEqual(centredOffset(0, 3, 2.f), -2.f));
    check(nearlyEqual(centredOffset(1, 3, 2.f), 0.f));
    check(nearlyEqual(centredOffset(1, 2, 1.f), 0.5f));
};

auto tLightBuilders = test("Lights/buildersAimAndScaleTheLight") = []
{
    auto sun = makeSunLight({0.f, -2.f, 0.f});
    check(sun.type == LightType::Directional);
    check(nearVec3(sun.direction, {0.f, -1.f, 0.f}));
    check(nearlyEqual(sun.intensity, 3.f));

    auto point = makePointLight({1.f, 2.f, 3.f}, 5.f);
    check(point.type == LightType::Point && point.position == Vec3 {1.f, 2.f, 3.f});
    check(nearlyEqual(point.intensity, 5.f));

    auto spot = makeSpotLight({0.f, 4.f, 0.f}, {0.f, 0.f, 0.f});
    check(spot.type == LightType::Spot);
    check(nearVec3(spot.direction, {0.f, -1.f, 0.f}));
    check(nearlyEqual(spot.outerConeAngle, 0.8f));

    check(lightTypeName(LightType::Spot) == "spot");
    check(lightTypeName(LightType::Directional) == "directional");
};

auto tPlaceLight = test("Lights/placeLightUsesTheNodeOriginAndMinusZ") = []
{
    auto light = Light {};
    light.type = LightType::Spot;
    light.intensity = 7.f;

    auto world = Mat4::translation({1.f, 2.f, 3.f});
    auto placed = placeLight(light, world);

    check(placed.type == LightType::Spot);
    check(nearVec3(placed.position, {1.f, 2.f, 3.f}));
    check(nearVec3(placed.direction, {0.f, 0.f, -1.f}));
    check(nearlyEqual(placed.range, 0.f));
};

auto tAddLightNode = test("SceneBuilding/addLightNodeIsGatheredOnceRooted") = []
{
    auto model = modelWithScene();
    auto node = addLightNode(model, Light {}, {.translation = {0.f, 3.f, 0.f}});

    check(model.lights.size() == 1 && model.nodes[node].lightIndex == 0);
    check(gatherSceneLights(model).empty());

    model.scenes[0].roots.add(node);
    auto lights = gatherSceneLights(model);
    check(lights.size() == 1 && nearVec3(lights[0].position, {0.f, 3.f, 0.f}));
};

auto tLightShadowProperty =
    test("SceneBuilding/castsShadowsPropertyTurnsShadowOff") = []
{
    auto model = modelWithScene();
    auto shadowed = addLightNode(model, Light {}, {});
    auto unshadowed = addLightNode(model, Light {}, {});
    model.nodes[unshadowed].extras = parseExtras(R"({"castsShadows": false})");
    model.scenes[0].roots.add(shadowed);
    model.scenes[0].roots.add(unshadowed);

    auto lights = gatherSceneLights(model);
    auto casting = std::ranges::count_if(
        lights, [](const PunctualLight& light) { return light.castsShadows; });
    check(lights.size() == 2);
    check(casting == 1);
};

auto tFindNode = test("SceneBuilding/findNodeAndMeshCentre") = []
{
    auto model = modelWithScene();
    addMeshNode(model, {5.f, 0.f, 0.f});

    auto quad = findNode(model, "Quad");
    check(quad == 0);
    check(findNode(model, "Missing") == -1);

    auto worlds = worldMatrices(model);
    auto centre = meshCentre(model, quad, worlds);
    check(centre.has_value() && nearVec3(*centre, {5.f, 0.f, 0.f}));
    check(!meshCentre(model, -1, worlds).has_value());
};

auto tSceneBounds = test("SceneBuilding/sceneBoundsPlacesEachMesh") = []
{
    auto model = modelWithScene();
    addMeshNode(model, {5.f, 0.f, 0.f});
    addMeshNode(model, {-5.f, 0.f, 0.f});

    auto bounds = sceneBounds(model);
    check(bounds.minimum == Vec3 {-6.f, -1.f, 0.f});
    check(bounds.maximum == Vec3 {6.f, 1.f, 0.f});
};

auto tSceneBoundsMatchImport =
    test("SceneBuilding/sceneBoundsMatchesTheImporter") = []
{
    auto result =
        importGltf(FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "MultiMaterial.glb");
    check(result.model.has_value());

    if (result.model)
        check(sceneBounds(*result.model) == result.model->bounds);
};

auto tExpandInstances = test("SceneBuilding/expandInstancesMakesAChildEach") = []
{
    auto model = modelWithScene();
    auto node = addMeshNode(model, {});
    model.nodes[node].instances.add({.translation = {1.f, 0.f, 0.f}});
    model.nodes[node].instances.add({.translation = {2.f, 0.f, 0.f}});
    model.nodes[node].instances.add({.translation = {3.f, 0.f, 0.f}});

    auto expanded = expandInstances(model);

    check(expanded.nodes.size() == 4);
    check(expanded.nodes[node].meshIndex == -1);
    check(expanded.nodes[node].instances.empty());
    check(expanded.nodes[node].children.size() == 3);
    check(expanded.nodes[3].parent == node && expanded.nodes[3].meshIndex == 0);
    check(sceneBounds(expanded) == sceneBounds(model));
};

auto tInstanceRepeats =
    test("SceneBuilding/repeatedNodesBecomeOneInstancedNode") = []
{
    auto model = modelWithScene();
    addMeshNode(model, {1.f, 0.f, 0.f});

    for (auto x: {3.f, 5.f, 9.f})
    {
        auto node = model.nodes[0];
        node.local.translation.x = x;
        node.name = x > 8.f ? "Kept" : "Quad";
        node.local.scale = {-1.f, 2.f, 1.f};
        model.nodes.add(node);
        model.scenes[0].roots.add(model.nodes.size() - 1);
    }

    auto merged = instanceRepeatedNodes(
        model, [](const Node& node) { return node.name != "Kept"; });

    check(merged.nodes.size() == 5);
    check(merged.nodes[0].meshIndex == -1 && merged.nodes[1].meshIndex == -1);
    check(merged.nodes[3].meshIndex == 0, "the one refused still draws itself");
    check(merged.nodes[4].instances.size() == 3);
    check(merged.scenes[0].roots.contains(4));

    auto bounds = sceneBounds(merged);
    auto before = sceneBounds(model);
    check(nearVec3(bounds.minimum, before.minimum)
          && nearVec3(bounds.maximum, before.maximum));
};

auto tFirstCamera = test("SceneCamera/firstCameraNodeAndCameraAtNode") = []
{
    auto model = modelWithScene();
    check(firstCameraNode(model) == -1);

    addMeshNode(model, {});
    auto cameraNode = addCameraNode(model, {0.f, 1.f, 4.f});
    check(firstCameraNode(model) == cameraNode);

    auto worlds = worldMatrices(model);
    auto camera = cameraAtNode(model, cameraNode, worlds);
    check(camera.has_value());

    if (camera)
    {
        check(nearVec3(camera->eye, {0.f, 1.f, 4.f}));
        check(nearlyEqual(camera->verticalFov, 0.6f));
        check(nearVec3(camera->forward(), {0.f, 0.f, -1.f}));
    }

    check(!cameraAtNode(model, 0, worlds).has_value());
    check(!cameraAtNode(model, 9, worlds).has_value());
};

auto tAssetSorting = test("AssetFiles/sortsModelsAndEnvironmentsInOrder") = []
{
    auto files = sortAssetFiles(Vector<std::string> {
        "a.txt", "sky.hdr", "b.glb", "c.OBJ", "d.blend", "studio.hdr", "e.gltf"});

    check(files.models.size() == 4);
    check(files.environments.size() == 2);
    check(files.firstModel() == FilePath {"b.glb"});
    check(files.firstEnvironment() == FilePath {"sky.hdr"});
    check(!files.empty());

    auto nothing = sortAssetFiles(Vector<std::string> {"notes.txt"});
    check(nothing.empty() && !nothing.firstModel().has_value());

    check(isModelFile(FilePath {"x.glb"}) && !isModelFile(FilePath {"x.hdr"}));
    check(isEnvironmentFile(FilePath {"x.hdr"}));
    check(toFilePaths({"a", "b"}).size() == 2);
};

auto tPickerExtensions = test("AssetFiles/pickerExtensionsFollowTheKinds") = []
{
    auto everything = pickerExtensions();
    check(everything.size() == 10);
    check(hasExtension(everything, "mtl") && hasExtension(everything, "bin"));

    auto gltfOnly = pickerExtensions(
        {.obj = false, .blend = false, .environments = false, .companions = false});
    check(gltfOnly.size() == 2);
    check(gltfOnly[0] == "glb" && gltfOnly[1] == "gltf");

    auto scenes = pickerExtensions({.environments = false, .companions = false});
    check(scenes.size() == 4 && !hasExtension(scenes, "mtl"));
};

auto tExposure = test("Exposure/stepExposureMovesInStopsWithinLimits") = []
{
    check(nearlyEqual(stepExposure(1.f, 1.f), 2.f));
    check(nearlyEqual(stepExposure(1.f, -2.f), 0.25f));
    check(stepExposure(200.f, 4.f) == maximumExposure);
    check(stepExposure(0.01f, -8.f) == minimumExposure);
};

auto tWrapIndex = test("Wrap/wrapIndexCyclesBothWays") = []
{
    check(wrapIndex(0, 3) == 0);
    check(wrapIndex(3, 3) == 0);
    check(wrapIndex(-1, 3) == 2);
    check(wrapIndex(-4, 3) == 2);
    check(wrapIndex(7, 3) == 1);
};

auto tClipNames = test("Animation/clipDisplayNameNamesUnnamedClips") = []
{
    auto model = makeSkinnedStrip();
    model.animations[1].name.clear();

    check(clipDisplayName(model, 0) == "Bend");
    check(clipDisplayName(model, 1) == "Clip 2");
    check(clipDisplayName(model, 2) == "(none)");
    check(clipDisplayName(model, -1) == "(none)");
};

auto tTogglePlaying = test("Animation/togglePlayingFlipsPlayback") = []
{
    auto model = makeSkinnedStrip();
    auto player = AnimationPlayer {model};
    player.play(0);
    check(player.isPlaying());

    player.togglePlaying();
    check(!player.isPlaying());

    player.togglePlaying();
    check(player.isPlaying());
};

auto tBuiltInEnvironments = test("Environments/builtInEnvironmentsNeedNoFile") = []
{
    auto environments = builtInEnvironments();

    check(environments.size() == 2);
    check(environments[0].name == "Studio" && environments[0].image.isValid());
    check(environments[1].name == "White furnace");

    auto furnace = makeWhiteFurnaceEnvironment();
    check(furnace.width == 64 && furnace.height == 32);
    check(furnace.at(10, 20) == Vec3 {1.f, 1.f, 1.f});
};
