#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;
using eacp::Maths::nearlyEqual;

namespace
{
const auto red = Vec4 {0.8f, 0.1f, 0.1f, 1.f};
const auto blue = Vec4 {0.1f, 0.2f, 0.9f, 1.f};

Material makeMaterial(const std::string& name, const Vec4& colour)
{
    auto material = Material {};
    material.name = name;
    material.baseColourFactor = colour;
    return material;
}

Primitive makeUnitQuad(int materialIndex,
                       float depth,
                       const Vec4& colour = {1.f, 1.f, 1.f, 1.f})
{
    auto primitive = Primitive {};
    primitive.materialIndex = materialIndex;
    appendQuad(primitive,
               {{{-1.f, -1.f, depth},
                 {1.f, -1.f, depth},
                 {1.f, 1.f, depth},
                 {-1.f, 1.f, depth}}},
               {0.f, 0.f, 1.f},
               colour);
    return primitive;
}

// One mesh, a red quad and a blue one behind it, drawn by a node at each of
// `translations`.
Model makeTwoMaterialModel(const Vector<Vec3>& translations)
{
    auto model = Model {};
    model.materials.add(makeMaterial("Red", red));
    model.materials.add(makeMaterial("Blue", blue));

    auto mesh = Mesh {};
    mesh.name = "Quads";
    mesh.primitives.add(makeUnitQuad(0, 0.f, {0.5f, 1.f, 1.f, 1.f}));
    mesh.primitives.add(makeUnitQuad(1, -1.f));
    model.meshes.add(mesh);

    model.scenes.add(Scene {});
    model.defaultScene = 0;

    for (const auto& translation: translations)
    {
        auto node = Node {};
        node.meshIndex = 0;
        node.local.translation = translation;
        model.nodes.add(node);
        model.scenes[0].roots.add(model.nodes.size() - 1);
    }

    return model;
}

Vec3 getTriangleFacing(const ExtractedMesh& mesh, int triangle)
{
    const auto& a = mesh.positions[mesh.indices[triangle * 3]];
    const auto& b = mesh.positions[mesh.indices[triangle * 3 + 1]];
    const auto& c = mesh.positions[mesh.indices[triangle * 3 + 2]];
    return normalize(cross(b - a, c - a));
}

bool hasPlacementOfNode(const ExtractedMesh& mesh, int nodeIndex)
{
    for (const auto& placement: mesh.placements)
        if (placement.nodeIndex == nodeIndex)
            return true;

    return false;
}
} // namespace

auto tSrgbRoundTrip = test("MaterialColours/srgbAndLinearRoundTrip") = []
{
    check(nearlyEqual(convertSrgbToLinear(0.5f), 0.21404f, 1e-4f));
    check(nearlyEqual(convertLinearToSrgb(0.21404f), 0.5f, 1e-4f));
    check(convertSrgbToLinear(0.f) == 0.f);
    check(nearlyEqual(convertSrgbToLinear(1.f), 1.f));
    check(nearlyEqual(convertLinearToSrgb(1.f), 1.f));

    for (auto channel = 0.f; channel <= 1.f; channel += 0.05f)
        check(nearlyEqual(
            convertLinearToSrgb(convertSrgbToLinear(channel)), channel, 1e-5f));

    auto colour = convertSrgbToLinear(Vec4 {0.5f, 0.f, 1.f, 0.25f});
    check(nearPerAxis(colour, {0.21404f, 0.f, 1.f, 0.25f}, 1e-4f));
};

auto tMaterialColourList = test("MaterialColours/listsNamesAndBothSpaces") = []
{
    auto model = makeTwoMaterialModel({});
    auto colours = listMaterialColours(model);

    check(colours.size() == 2);
    check(colours[1].materialIndex == 1 && colours[1].name == "Blue");
    check(colours[1].linear == blue);
    check(nearPerAxis(colours[1].srgb, convertLinearToSrgb(blue)));
    check(nearPerAxis(getBaseColourInSrgb(model.materials[0]),
                      convertLinearToSrgb(red)));
    check(findMaterialIndex(model, "Blue") == 1);
    check(findMaterialIndex(model, "Green") == -1);
};

auto tPalette = test("MaterialColours/paletteOverridesByName") = []
{
    auto model = makeTwoMaterialModel({});
    auto palette = MaterialPalette {};
    check(palette.empty());

    palette.setLinearColour("Red", {0.f, 1.f, 0.f, 1.f});
    palette.setSrgbColour("Red", {0.5f, 0.5f, 0.5f, 1.f});
    check(palette.entries.size() == 1);

    auto grey = convertSrgbToLinear(0.5f);
    check(nearPerAxis(*palette.findLinearColour("Red"), {grey, grey, grey, 1.f}));
    check(!palette.findLinearColour("Blue").has_value());
    check(nearPerAxis(palette.getLinearColourFor(model.materials[0]),
                      {grey, grey, grey, 1.f}));
    check(palette.getLinearColourFor(model.materials[1]) == blue);
    check(palette.getLinearColourFor(model, -1) == Vec4 {1.f, 1.f, 1.f, 1.f});
    check(palette.getLinearColourFor(model, 7) == Vec4 {1.f, 1.f, 1.f, 1.f});
};

auto tBakedPerMaterial =
    test("MeshExtraction/bakedMergesEachMaterialAcrossNodes") = []
{
    auto model = makeTwoMaterialModel({{3.f, 0.f, 0.f}, {-3.f, 0.f, 0.f}});
    auto meshes = extractMeshes(model);

    check(meshes.size() == 2);

    const auto* redMesh = findExtractedMesh(meshes, "Red");
    check(redMesh != nullptr);

    if (redMesh == nullptr)
        return;

    check(redMesh->materialIndex == 0);
    check(redMesh->materialColour == red);
    check(redMesh->meshIndex == 0);
    check(redMesh->getNumVertices() == 8 && redMesh->getNumTriangles() == 4);
    check(redMesh->positions.size() == 8 && redMesh->normals.size() == 8);
    check(redMesh->tangents.empty() && redMesh->uv0.empty());
    check(redMesh->uv1.empty() && redMesh->colours.empty());
    check(redMesh->bounds.minimum == Vec3 {-4.f, -1.f, 0.f});
    check(redMesh->bounds.maximum == Vec3 {4.f, 1.f, 0.f});
    check(nearlyEqual(redMesh->boundingRadius, std::sqrt(17.f)));

    check(redMesh->placements.size() == 1);
    check(redMesh->placements[0].nodeIndex == -1);
    check(redMesh->placements[0].transform == Mat4 {});

    for (auto index: redMesh->indices)
        check(index < 8u);

    const auto* blueMesh = findExtractedMesh(meshes, "Blue");
    check(blueMesh != nullptr && blueMesh->bounds.minimum.z == -1.f);
    check(findExtractedMesh(meshes, "Green") == nullptr);
};

auto tKeptAsPlacements =
    test("MeshExtraction/keptTransformsGivePlacementsPerNode") = []
{
    auto model = makeTwoMaterialModel({{3.f, 0.f, 0.f}, {-3.f, 0.f, 0.f}});
    auto options = MeshExtractionOptions {};
    options.transforms = NodeTransforms::KeepAsPlacements;
    auto meshes = extractMeshes(model, options);

    check(meshes.size() == 2);

    for (const auto& mesh: meshes)
    {
        check(mesh.meshIndex == 0);
        check(mesh.getNumVertices() == 4 && mesh.getNumTriangles() == 2);
        check(mesh.bounds.minimum.x == -1.f && mesh.bounds.maximum.x == 1.f);
        check(mesh.placements.size() == 2);
        check(hasPlacementOfNode(mesh, 0) && hasPlacementOfNode(mesh, 1));

        for (const auto& placement: mesh.placements)
        {
            auto expected = placement.nodeIndex == 0 ? 3.f : -3.f;
            check(placement.transform == Mat4::translation({expected, 0.f, 0.f}));
            check(!placement.mirrored);
        }
    }
};

auto tPerPrimitive = test("MeshExtraction/onePerPrimitiveKeepsNodesApart") = []
{
    auto model = makeTwoMaterialModel({{3.f, 0.f, 0.f}, {-3.f, 0.f, 0.f}});
    auto options = MeshExtractionOptions {};
    options.grouping = MeshGrouping::OnePerPrimitive;
    auto meshes = extractMeshes(model, options);

    check(meshes.size() == 4);

    for (const auto& mesh: meshes)
    {
        check(mesh.getNumVertices() == 4);
        check(mesh.placements.size() == 1);
        check(mesh.placements[0].nodeIndex == 0
              || mesh.placements[0].nodeIndex == 1);
        auto centreX = mesh.bounds.centre().x;
        check(centreX == (mesh.placements[0].nodeIndex == 0 ? 3.f : -3.f));
    }
};

auto tEverythingWithMaterialColours =
    test("MeshExtraction/oneForEverythingColoursByMaterial") = []
{
    auto model = makeTwoMaterialModel({{0.f, 0.f, 0.f}});
    auto options = MeshExtractionOptions {};
    options.grouping = MeshGrouping::OneForEverything;
    options.colours = VertexColours::FromMaterial;
    options.palette.setLinearColour("Blue", {0.f, 0.f, 1.f, 1.f});
    auto meshes = extractMeshes(model, options);

    check(meshes.size() == 1);

    const auto& mesh = meshes[0];
    check(mesh.materialIndex == -1 && mesh.materialName.empty());
    check(mesh.getNumVertices() == 8 && mesh.colours.size() == 8);
    check(mesh.colours[0] == red);
    check(mesh.colours[7] == Vec4 {0.f, 0.f, 1.f, 1.f});
};

auto tMeshColours = test("MeshExtraction/vertexColoursFromMeshAndMaterial") = []
{
    auto model = makeTwoMaterialModel({{0.f, 0.f, 0.f}});
    auto options = MeshExtractionOptions {};
    options.colours = VertexColours::FromMesh;

    auto fromMesh = extractMeshes(model, options);
    const auto* redMesh = findExtractedMesh(fromMesh, "Red");
    check(redMesh != nullptr && redMesh->colours.size() == 4);

    if (redMesh != nullptr)
        check(redMesh->colours[0] == Vec4 {0.5f, 1.f, 1.f, 1.f});

    options.colours = VertexColours::FromMeshTimesMaterial;
    options.palette.setSrgbColour("Red", {1.f, 1.f, 1.f, 0.5f});

    auto multiplied = extractMeshes(model, options);
    redMesh = findExtractedMesh(multiplied, "Red");
    check(redMesh != nullptr);

    if (redMesh != nullptr)
    {
        check(nearPerAxis(redMesh->materialColour, {1.f, 1.f, 1.f, 0.5f}));
        check(nearPerAxis(redMesh->colours[0], {0.5f, 1.f, 1.f, 0.5f}));
    }
};

auto tMirroredBake = test("MeshExtraction/mirroredNodeKeepsFrontFaces") = []
{
    auto model = Model {};
    auto primitive = Primitive {};
    appendParallelogram(
        primitive, {0.f, 0.f, 0.f}, {2.f, 0.f, 0.f}, {0.f, 0.f, -3.f});

    auto mesh = Mesh {};
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);

    auto node = Node {};
    node.meshIndex = 0;
    node.local.scale = {-1.f, 2.f, 1.f};
    model.nodes.add(node);

    auto options = MeshExtractionOptions {};
    options.attributes.tangents = true;
    options.attributes.uv0 = true;
    auto meshes = extractMeshes(model, options);

    check(meshes.size() == 1);
    check(meshes[0].materialIndex == -1 && meshes[0].materialName.empty());
    check(meshes[0].uv0.size() == 4 && meshes[0].tangents.size() == 4);

    for (int triangle = 0; triangle < meshes[0].getNumTriangles(); ++triangle)
        check(nearPerAxis(getTriangleFacing(meshes[0], triangle), {0.f, 1.f, 0.f}));

    check(nearPerAxis(meshes[0].normals[0], {0.f, 1.f, 0.f}));
    check(nearPerAxis(meshes[0].tangents[0], {-1.f, 0.f, 0.f, -1.f}));
    check(meshes[0].bounds.minimum == Vec3 {-2.f, 0.f, -3.f});

    options.transforms = NodeTransforms::KeepAsPlacements;
    auto kept = extractMeshes(model, options);
    check(kept.size() == 1 && kept[0].placements.size() == 1);
    check(kept[0].placements[0].mirrored);
    check(nearPerAxis(kept[0].tangents[0], {1.f, 0.f, 0.f, 1.f}));
};

auto tNonUniformScaleNormals =
    test("MeshExtraction/nonUniformScaleKeepsNormalsPerpendicular") = []
{
    auto model = Model {};
    auto primitive = Primitive {};
    appendQuad(
        primitive,
        {{{0.f, 0.f, 0.f}, {1.f, 1.f, 0.f}, {1.f, 1.f, 1.f}, {0.f, 0.f, 1.f}}},
        normalize(Vec3 {1.f, -1.f, 0.f}));

    auto mesh = Mesh {};
    mesh.primitives.add(primitive);
    model.meshes.add(mesh);

    auto node = Node {};
    node.meshIndex = 0;
    node.local.scale = {4.f, 1.f, 1.f};
    model.nodes.add(node);

    auto meshes = extractMeshes(model);
    check(meshes.size() == 1);

    auto facing = getTriangleFacing(meshes[0], 0);
    check(nearPerAxis(meshes[0].normals[0], facing));
    check(nearlyEqual(length(meshes[0].normals[0]), 1.f));
};

auto tInstances = test("MeshExtraction/gpuInstancesBakeOrPlaceEach") = []
{
    auto model = makeTwoMaterialModel({{0.f, 0.f, 0.f}});
    model.nodes[0].instances.add({.translation = {10.f, 0.f, 0.f}});
    model.nodes[0].instances.add({.translation = {20.f, 0.f, 0.f}});
    model.nodes[0].instances.add({.translation = {30.f, 0.f, 0.f}});

    auto baked = extractMeshes(model);
    const auto* redMesh = findExtractedMesh(baked, "Red");
    check(redMesh != nullptr);

    if (redMesh != nullptr)
    {
        check(redMesh->getNumVertices() == 12);
        check(redMesh->placements.size() == 1
              && redMesh->placements[0].nodeIndex == 0);
        check(redMesh->bounds.maximum.x == 31.f);
    }

    auto options = MeshExtractionOptions {};
    options.transforms = NodeTransforms::KeepAsPlacements;
    auto kept = extractMeshes(model, options);
    redMesh = findExtractedMesh(kept, "Red");
    check(redMesh != nullptr);

    if (redMesh != nullptr)
    {
        check(redMesh->getNumVertices() == 4);
        check(redMesh->placements.size() == 3);
    }
};

auto tSkipsLinesAndHiddenNodes =
    test("MeshExtraction/skipsLinesAndNodesOutsideTheScene") = []
{
    auto model = makeTwoMaterialModel({{0.f, 0.f, 0.f}});
    model.meshes[0].primitives[1].topology = Topology::Lines;

    auto outside = Node {};
    outside.meshIndex = 0;
    outside.local.translation = {100.f, 0.f, 0.f};
    model.nodes.add(outside);

    auto meshes = extractMeshes(model);
    check(meshes.size() == 1);
    check(meshes[0].materialName == "Red");
    check(meshes[0].bounds.maximum.x == 1.f);
};

auto tMultiMaterialAsset = test("MeshExtraction/multiMaterialAssetByName") = []
{
    auto result =
        importGltf(FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "MultiMaterial.glb");
    check(result.model.has_value());

    if (!result.model)
        return;

    auto meshes = extractMeshes(*result.model);
    check(meshes.size() == 2);

    const auto* left = findExtractedMesh(meshes, "LeftRed");
    const auto* right = findExtractedMesh(meshes, "RightBlue");
    check(left != nullptr && right != nullptr);

    if (left == nullptr || right == nullptr)
        return;

    check(left->getNumVertices() == 24 && left->indices.size() == 36);
    check(nearPerAxis(left->materialColour, {0.9f, 0.15f, 0.15f, 1.f}));
    check(nearlyEqual(left->bounds.minimum.x, -1.2f));
    check(nearlyEqual(left->bounds.maximum.x, -0.2f));
    check(nearlyEqual(right->bounds.maximum.x, 1.2f));
    check(nearlyEqual(right->boundingRadius, std::sqrt(1.2f * 1.2f + 0.5f)));

    for (const auto& normal: left->normals)
        check(nearlyEqual(length(normal), 1.f, 1e-4f));

    auto colours = listMaterialColours(*result.model);
    check(colours.size() == 2 && colours[0].name == "LeftRed");
    check(nearPerAxis(colours[0].srgb,
                      convertLinearToSrgb(Vec4 {0.9f, 0.15f, 0.15f, 1.f})));
};
