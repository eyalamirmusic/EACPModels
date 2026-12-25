#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Base64.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
namespace Base64 = eacp::Base64;

namespace
{
bool isNear(const Vec3& a, const Vec3& b, float tolerance = 1e-4f)
{
    return length(a - b) < tolerance;
}

bool isNearNumber(double a, double b, double tolerance = 1e-4)
{
    return std::fabs(a - b) < tolerance;
}

// One triangle, (0,0,0), (2,0,0) and (0,0,2), as a base64 buffer.
std::string makeTriangleBufferUri()
{
    const float positions[] {0, 0, 0, 2, 0, 0, 0, 0, 2};
    auto raw = std::string(sizeof(positions), '\0');
    std::memcpy(raw.data(), positions, sizeof(positions));
    return "data:application/octet-stream;base64," + Base64::encode(raw);
}

// A floor drawn, a wall only collided with, a pillar both, an empty block
// box and a turned empty of the game's own kind ("ramp"), and three markers,
// one under a parent that is a marker too.
std::string makeGameLevelDocument()
{
    auto json = std::string(R"({
        "asset":{"version":"2.0","extras":{"blenderVersion":"5.3.1"}},
        "scene":0,
        "scenes":[{"name":"Level","nodes":[0,1,2,3,4,5,6],
                   "extras":{"level":"test","seed":7}}],
        "nodes":[
            {"name":"Floor","mesh":0},
            {"name":"Barn","translation":[10,0,0],"children":[7]},
            {"name":"Wall","mesh":1,"translation":[0,1,0],
             "extras":{"collision":"mesh","walkable":false}},
            {"name":"Block","translation":[1,2,3],"scale":[2,1,3],
             "extras":{"collision":"box","floating":1}},
            {"name":"Pillar","mesh":2,
             "extras":{"collision":"Sphere","collisionDrawn":true}},
            {"name":"Roof","rotation":[0,0.38268343,0,0.92387953],
             "extras":{"collision":"ramp"}},
            {"name":"Spot.Door","translation":[0,0,5],
             "extras":{"label":"door","facing":[1,0,0],"hidingPlace":true,
                       "priority":2,"weight":0.25,"tags":["a",1]}},
            {"name":"Spot.Ridge","translation":[0,8,0],
             "rotation":[0,0.70710678,0,0.70710678]}],
        "meshes":[
            {"name":"FloorMesh","extras":{"lod":0},
             "primitives":[{"attributes":{"POSITION":0},"material":0}]},
            {"name":"WallMesh","primitives":[{"attributes":{"POSITION":0}}]},
            {"name":"PillarMesh","primitives":[{"attributes":{"POSITION":0}}]}],
        "materials":[{"name":"Grass","extras":{"surface":"grass"}}],
        "accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3",
                      "count":3,"min":[0,0,0],"max":[2,0,2]}],
        "bufferViews":[{"buffer":0,"byteLength":36}],
        "buffers":[{"byteLength":36,"uri":")");
    json += makeTriangleBufferUri();
    return json + "\"}]}";
}

std::optional<Model> importGameLevel()
{
    auto document = makeGameLevelDocument();
    auto result = importGltf(asBytes(document));
    check(result.model.has_value(), result.error);
    return result.model;
}

const CollisionVolume* findVolume(const Model& model, std::string_view name)
{
    for (const auto& volume: model.collisionVolumes)
        if (volume.name == name)
            return &volume;

    return nullptr;
}
} // namespace

auto tExtrasEverywhere = test("GameMetadata/extrasOnAssetSceneMaterialAndMesh") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    check(model->extras.getString("blenderVersion") == "5.3.1");
    check(model->scenes.size() == 1);
    check(model->scenes[0].extras.getString("level") == "test");
    check(model->scenes[0].extras.getNumber("seed") == 7.0);
    check(model->materials[0].extras.getString("surface") == "grass");
    check(model->meshes[0].extras.getNumber("lod") == 0.0);
    check(model->nodes[0].extras.empty(), "a node with no extras has none");
};

auto tExtrasTyped = test("GameMetadata/extrasGettersReadOneTypeEach") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto& extras = model->nodes[6].extras;
    check(extras.contains("label") && !extras.contains("missing"));
    check(extras.getString("label") == "door");
    check(extras.getBool("hidingPlace") == true);
    check(extras.getNumber("priority") == 2.0);
    check(extras.getNumber("weight") == 0.25);
    check(extras.getVec3("facing") == Vec3 {1, 0, 0});
    check(!extras.getString("priority").has_value());
    check(!extras.getNumber("label").has_value());
    check(!extras.getNumber("missing").has_value());
    check(!extras.getNumbers("tags").has_value(), "mixed arrays are not numbers");
    check(!extras.getVec3("weight").has_value());
    check(extras.find("tags") != nullptr && extras.find("tags")->isArray());

    check(model->nodes[3].extras.getBool("floating") == true,
          "a number is a boolean, as older Blenders store one");
    check(model->nodes[2].extras.getBool("walkable") == false);
};

auto tExtrasParse = test("GameMetadata/malformedOrNonObjectExtras") = []
{
    check(parseExtras("{not json").empty());
    check(parseExtras("").empty());

    auto list = parseExtras("[1,2]");
    check(!list.empty());
    check(!list.getString("0").has_value() && !list.contains("0"));
};

auto tCollisionVolumes = test("GameMetadata/collisionVolumesInNodeOrder") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto& volumes = model->collisionVolumes;
    check(volumes.size() == 4);
    if (volumes.size() != 4)
        return;

    check(volumes[0].name == "Wall" && volumes[1].name == "Block"
          && volumes[2].name == "Pillar" && volumes[3].name == "Roof");
    check(volumes[0].nodeIndex == 2);
};

auto tCollisionMesh = test("GameMetadata/collisionOnlyMeshLeavesTheDrawnMeshes") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto* wall = findVolume(*model, "Wall");
    check(wall != nullptr);
    if (wall == nullptr)
        return;

    check(wall->shape == CollisionShape::TriangleMesh && wall->kind == "mesh");
    check(wall->points.size() == 3 && wall->indices.size() == 3);
    if (wall->points.size() == 3)
        check(isNear(wall->points[1], {2, 1, 0}), "points are in world space");
    check(isNear(wall->box.centre, {1, 1, 1}));
    check(isNear(wall->box.halfExtents, {1, 0, 1}));
    check(wall->extras.getBool("walkable") == false);

    check(model->nodes[2].meshIndex == -1, "the wall is not drawn");
    check(model->meshes.size() == 2, "and its mesh, used by no drawn node, is gone");
    check(model->meshes[0].name == "FloorMesh"
          && model->meshes[1].name == "PillarMesh");
    check(model->nodes[0].meshIndex == 0 && model->nodes[4].meshIndex == 1);
    check(isNear(model->bounds.maximum, {2, 0, 2}),
          "the scene's bounds leave the wall out");
};

auto tCollisionBox = test("GameMetadata/emptyIsAUnitCubePlacedByItsNode") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto* block = findVolume(*model, "Block");
    check(block != nullptr);
    if (block == nullptr)
        return;

    check(block->shape == CollisionShape::Box);
    check(isNear(block->box.centre, {1, 2, 3}));
    check(isNear(block->box.halfExtents, {2, 1, 3}));
    check(block->box.isAxisAligned());
    check(isNearNumber(block->radius, 3.0));
    check(block->points.size() == 8 && block->indices.size() == 36);

    auto bounds = block->box.axisAlignedBounds();
    check(isNear(bounds.minimum, {-1, 1, 0}) && isNear(bounds.maximum, {3, 3, 6}));
};

auto tCollisionDrawn = test("GameMetadata/collisionDrawnKeepsTheMeshDrawn") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto* pillar = findVolume(*model, "Pillar");
    check(pillar != nullptr);
    if (pillar == nullptr)
        return;

    check(pillar->shape == CollisionShape::Sphere, "kinds ignore case");
    check(pillar->kind == "Sphere");
    check(isNearNumber(pillar->radius, 1.0));
    check(model->nodes[4].meshIndex >= 0);
};

auto tCollisionCustom = test("GameMetadata/customKindKeepsItsNameAndBox") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    const auto* roof = findVolume(*model, "Roof");
    check(roof != nullptr);
    if (roof == nullptr)
        return;

    check(roof->shape == CollisionShape::Custom && roof->kind == "ramp");
    check(!roof->box.isAxisAligned(), "turned 45 degrees about y");
    auto bounds = roof->box.axisAlignedBounds();
    check(isNear(bounds.maximum, {std::sqrt(2.f), 1, std::sqrt(2.f)}));
};

auto tCollisionKinds = test("GameMetadata/collisionShapeForEveryKindName") = []
{
    check(getCollisionShapeForKind("box") == CollisionShape::Box);
    check(getCollisionShapeForKind("BOX") == CollisionShape::Box);
    check(getCollisionShapeForKind("sphere") == CollisionShape::Sphere);
    check(getCollisionShapeForKind("convex") == CollisionShape::ConvexHull);
    check(getCollisionShapeForKind("convexHull") == CollisionShape::ConvexHull);
    check(getCollisionShapeForKind("hull") == CollisionShape::ConvexHull);
    check(getCollisionShapeForKind("mesh") == CollisionShape::TriangleMesh);
    check(getCollisionShapeForKind("trimesh") == CollisionShape::TriangleMesh);
    check(getCollisionShapeForKind("ramp") == CollisionShape::Custom);
    check(getCollisionShapeForKind("") == CollisionShape::Custom);
};

auto tMarkers = test("GameMetadata/markersAreTheScenesEmpties") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    auto markers = findMarkers(*model);
    check(markers.size() == 3, "not the drawn nodes, nor the collision empties");
    if (markers.size() != 3)
        return;

    check(markers[0].name == "Barn" && markers[1].name == "Spot.Door"
          && markers[2].name == "Spot.Ridge");

    const auto& ridge = markers[2];
    check(isNear(ridge.position, {10, 8, 0}), "placed by its parent");
    check(isNear(ridge.rotation * Vec3 {1, 0, 0}, {0, 0, -1}));
    check(isNear(ridge.scale, {1, 1, 1}));
    check(isNear(transformPoint(ridge.world, {}), ridge.position));
    check(markers[1].extras.getString("label") == "door");
};

auto tMarkerLookup = test("GameMetadata/findMarkerAndNodeByName") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    auto spots = findMarkersWithPrefix(*model, "Spot.");
    check(spots.size() == 2);

    auto floor = findMarker(*model, "Floor");
    check(floor.has_value() && floor->nodeIndex == 0, "any node, drawn or not");
    check(!findMarker(*model, "Nope").has_value());

    check(findNode(*model, "Wall") == 2);
    check(findNode(*model, "Nope") == -1);
};

auto tCollisionExtraction =
    test("GameMetadata/extractedMeshesLeaveCollisionOnlyMeshesOut") = []
{
    auto model = importGameLevel();
    if (!model)
        return;

    auto totalVertices = 0;
    for (const auto& mesh: extractMeshes(*model))
        totalVertices += mesh.getNumVertices();

    check(totalVertices == 6,
          "the floor's and the pillar's triangles, not the wall's");
};

namespace
{
// A collision-only wall and a drawn rock, each with a coarser MSFT_lod level
// outside the scene. The wall's mesh comes first, so removing it moves the
// rock's.
std::string makeLevelsOfDetailWithCollisionDocument()
{
    auto json = std::string(R"({
        "asset":{"version":"2.0"},
        "extensionsUsed":["MSFT_lod"],
        "scene":0,
        "scenes":[{"nodes":[0,2]}],
        "nodes":[
            {"name":"Wall","mesh":0,"extras":{"collision":"box"},
             "extensions":{"MSFT_lod":{"ids":[1]}}},
            {"name":"Wall_LOD1","mesh":1},
            {"name":"Rock","mesh":2,"extensions":{"MSFT_lod":{"ids":[3]}}},
            {"name":"Rock_LOD1","mesh":3}],
        "meshes":[
            {"name":"WallMesh","primitives":[{"attributes":{"POSITION":0}}]},
            {"name":"WallCoarse","primitives":[{"attributes":{"POSITION":0}}]},
            {"name":"RockMesh","primitives":[{"attributes":{"POSITION":0}}]},
            {"name":"RockCoarse","primitives":[{"attributes":{"POSITION":0}}]}],
        "accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3",
                      "count":3,"min":[0,0,0],"max":[2,0,2]}],
        "bufferViews":[{"buffer":0,"byteLength":36}],
        "buffers":[{"byteLength":36,"uri":")");
    json += makeTriangleBufferUri();
    return json + "\"}]}";
}
} // namespace

auto tCollisionLevels = test("GameMetadata/collisionDropsItsLevelsOfDetail") = []
{
    auto document = makeLevelsOfDetailWithCollisionDocument();
    auto result = importGltf(asBytes(document));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.collisionVolumes.size() == 1);
    check(model.meshes.size() == 2, "the wall and its coarser level are gone");
    if (model.meshes.size() != 2)
        return;

    check(model.meshes[0].name == "RockMesh"
          && model.meshes[1].name == "RockCoarse");
    check(model.nodes[1].meshIndex == -1);

    check(model.levelOfDetailChains.size() == 1, "only the rock's chain is left");
    if (model.levelOfDetailChains.size() != 1)
        return;

    const auto& chain = model.levelOfDetailChains[0];
    check(chain.nodeIndex == 2 && chain.levels.size() == 2);
    if (chain.levels.size() != 2)
        return;

    check(chain.levels[0].meshIndex == 0 && model.nodes[2].meshIndex == 0);
    check(chain.levels[1].meshIndex == 1 && model.nodes[3].meshIndex == 1,
          "the chain's mesh indices follow the meshes that moved");
};

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
namespace
{
FilePath gameMarkersAsset(std::string_view name)
{
    return FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / name;
}
} // namespace

// Made in Blender by Tools/blender/make_game_markers.py and exported through
// Tools/blender/export_gltf.py: see that script for the scene.
auto tOwnGameMarkers = test("OwnAssets/gameMarkers") = []
{
    auto result = importGltf(gameMarkersAsset("GameMarkers.glb"));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.extras.getString("blenderVersion").has_value());
    check(model.scenes[0].extras.getString("level") == "test");
    check(model.meshes.size() == 2, "the floor and the ball; collision is gone");
    check(isNearNumber(model.bounds.maximum.y, 1.0), "the loft is not drawn");

    auto grass = false;
    for (const auto& material: model.materials)
        grass = grass || material.extras.getString("surface") == "grass";
    check(grass);

    auto floorLod = std::optional<double> {};
    for (const auto& mesh: model.meshes)
        if (mesh.name == "Floor")
            floorLod = mesh.extras.getNumber("lod");
    check(floorLod == 0.0, "the mesh data's custom properties");

    check(model.collisionVolumes.size() == 6);

    const auto* ball = findVolume(model, "Ball");
    const auto* loft = findVolume(model, "Loft");
    const auto* rock = findVolume(model, "Rock");
    const auto* roof = findVolume(model, "Roof");
    const auto* trough = findVolume(model, "Trough");
    const auto* wall = findVolume(model, "Wall");
    check(ball && loft && rock && roof && trough && wall);
    if (!(ball && loft && rock && roof && trough && wall))
        return;

    check(ball->shape == CollisionShape::Sphere
          && isNearNumber(ball->radius, 0.5, 1e-3));
    check(isNear(ball->box.centre, {-3, 0.5f, 3}));

    check(loft->shape == CollisionShape::Box && loft->box.isAxisAligned());
    check(isNear(loft->box.centre, {3, 5, 0}));
    check(isNear(loft->box.halfExtents, {2, 0.15f, 2}));
    check(loft->extras.getBool("floating") == true);

    check(rock->shape == CollisionShape::ConvexHull);
    check(rock->points.size() == 12, "an icosahedron, welded");
    check(rock->indices.size() == 60);

    check(roof->shape == CollisionShape::Custom && roof->kind == "ramp");
    check(isNear(roof->box.centre, {-3, 2.5f, -3}));
    check(roof->points.size() == 6 && roof->indices.size() == 24);

    check(trough->kind == "mesh", "the Collision collection's default");
    check(isNear(trough->box.halfExtents, {0.8f, 0.4f, 0.4f}));

    check(wall->shape == CollisionShape::Box && !wall->box.isAxisAligned());
    check(isNear(wall->box.centre, {0, 1.5f, -4}));
    check(isNear(wall->box.halfExtents, {2, 1.5f, 0.5f}));

    auto spots = findMarkersWithPrefix(model, "Spot.");
    check(spots.size() == 2);
    if (spots.size() != 2)
        return;

    check(spots[0].name == "Spot.Door" && isNear(spots[0].position, {1, 0, 3}));

    const auto& ridge = spots[1];
    check(isNear(ridge.position, {0, 5, -2}));
    check(isNear(ridge.rotation * Vec3 {1, 0, 0}, {0, 0, -1}),
          "Blender's quarter turn about z is one about y");
    check(ridge.extras.getBool("hidingPlace") == true);
    check(ridge.extras.getNumber("priority") == 2.0);
    check(ridge.extras.getNumber("weight") == 0.25);
    check(ridge.extras.getString("label") == "ridge");
    check(ridge.extras.getVec3("facing") == Vec3 {1, 0, 0});
};
#endif
