#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <cmath>
#include <string>

using namespace nano;
using eacp::TemporaryFile;
namespace Files = eacp::Files;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
constexpr std::string_view unitQuad = "v 0 0 0\n"
                                      "v 1 0 0\n"
                                      "v 1 1 0\n"
                                      "v 0 1 0\n";

const Primitive& onlyPrimitive(const Model& model)
{
    return model.meshes[0].primitives[0];
}

bool hasWarningContaining(const Model& model, std::string_view text)
{
    for (const auto& warning: model.warnings)
        if (warning.find(text) != std::string::npos)
            return true;

    return false;
}
} // namespace

auto tObjQuad = test("ObjImporter/quadFansIntoTwoFlatTriangles") = []
{
    auto result = importObjText(std::string {unitQuad} + "f 1 2 3 4\n");

    check(result.model.has_value(), result.error);
    const auto& model = *result.model;
    check(model.meshes.size() == 1 && model.nodes.size() == 1);
    check(model.scenes.size() == 1 && model.defaultScene == 0);
    check(model.scenes[0].roots.size() == 1);

    const auto& primitive = onlyPrimitive(model);
    check(primitive.indices.size() == 6);
    check(primitive.vertices.size() == 6, "faces without normals are not welded");

    for (const auto& vertex: primitive.vertices)
        check(near(vertex.normal, {0.f, 0.f, 1.f}));

    check(near(model.bounds.minimum, {0.f, 0.f, 0.f}));
    check(near(model.bounds.maximum, {1.f, 1.f, 0.f}));
};

auto tObjWelded = test("ObjImporter/sharedCornersWithNormalsAreWelded") = []
{
    auto text = std::string {unitQuad}
                + "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 1\n"
                  "f 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n";
    auto result = importObjText(text);

    check(result.model.has_value(), result.error);
    const auto& primitive = onlyPrimitive(*result.model);
    check(primitive.vertices.size() == 4);
    check(primitive.indices.size() == 6);
};

auto tObjNegative = test("ObjImporter/negativeIndicesCountBackFromTheEnd") = []
{
    auto result = importObjText(std::string {unitQuad} + "f -4 -3 -2\n");

    check(result.model.has_value(), result.error);
    const auto& primitive = onlyPrimitive(*result.model);
    check(near(primitive.vertices[0].position, {0.f, 0.f, 0.f}));
    check(near(primitive.vertices[2].position, {1.f, 1.f, 0.f}));
};

auto tObjUv = test("ObjImporter/uvsFlipToTheTopLeftOrigin") = []
{
    auto result = importObjText(std::string {unitQuad}
                                + "vt 0.5 0.25\nvn 0 0 1\nf 1/1/1 2/1/1 3/1/1\n");

    check(result.model.has_value(), result.error);
    const auto& vertex = onlyPrimitive(*result.model).vertices[0];
    check(near(vertex.uv0.x, 0.5f) && near(vertex.uv0.y, 0.75f));
};

auto tObjVertexColour = test("ObjImporter/vertexColoursAreRead") = []
{
    auto result =
        importObjText("v 0 0 0 1 0 0\nv 1 0 0 1 0 0\nv 0 1 0 1 0 0\nf 1 2 3\n");

    check(result.model.has_value(), result.error);
    const auto& colour = onlyPrimitive(*result.model).vertices[0].colour;
    check(near(colour.x, 1.f) && near(colour.y, 0.f) && near(colour.w, 1.f));
};

auto tObjObjects = test("ObjImporter/objectsBecomeMeshesAndMaterialsPrimitives") = []
{
    auto text = std::string {unitQuad}
                + "o First\nusemtl Red\nf 1 2 3\nusemtl Blue\nf 1 3 4\n"
                  "usemtl Red\nf 2 3 4\no Second\nf 1 2 4\n";
    auto result = importObjText(text);

    check(result.model.has_value(), result.error);
    const auto& model = *result.model;
    check(model.meshes.size() == 2);
    check(model.meshes[0].name == "First" && model.meshes[1].name == "Second");
    check(model.meshes[0].primitives.size() == 2, "Red's two faces share one");
    check(model.meshes[0].primitives[0].indices.size() == 6);
    check(model.nodes.size() == 2 && model.nodes[1].meshIndex == 1);
    check(model.scenes[0].roots.size() == 2);
    check(hasWarningContaining(model, "Red"), "undefined materials are reported");
};

auto tObjMtl = test("ObjImporter/mtlMaterialsMapToMetallicRoughness") = []
{
    auto folder = TemporaryFile {};
    check(Files::createDirectories(folder.path()));
    Files::writeFile(folder.path() / "scene.mtl",
                     "newmtl Glass\nKd 0.2 0.4 0.6\nd 0.5\nNs 250\nKe 1 0.5 0\n"
                     "newmtl Metal\nKd 1 1 1\nPr 0.3\nNs 1000\nPm 1\n"
                     "map_Kd -s 1 1 1 missing.png\n");
    Files::writeFile(folder.path() / "scene.obj",
                     std::string {"mtllib scene.mtl\n"} + std::string {unitQuad}
                         + "usemtl Glass\nf 1 2 3\nusemtl Metal\nf 1 3 4\n");

    auto result = importObj(folder.path() / "scene.obj");

    check(result.model.has_value(), result.error);
    const auto& materials = result.model->materials;
    check(materials.size() == 2);

    const auto& glass = materials[0];
    check(glass.name == "Glass");
    check(near(glass.baseColourFactor.x, 0.2f)
          && near(glass.baseColourFactor.z, 0.6f));
    check(near(glass.baseColourFactor.w, 0.5f)
          && glass.alphaMode == AlphaMode::Blend);
    check(near(glass.roughnessFactor, 0.5f), "Ns 250 is Blender's roughness 0.5");
    check(near(glass.metallicFactor, 0.f));
    check(near(glass.emissiveFactor, {1.f, 0.5f, 0.f}));

    const auto& metal = materials[1];
    check(near(metal.roughnessFactor, 0.3f), "Pr wins over Ns");
    check(near(metal.metallicFactor, 1.f));
    check(metal.alphaMode == AlphaMode::Opaque);
    check(metal.baseColourTexture.textureIndex == -1);
    check(hasWarningContaining(*result.model, "missing.png"));
    check(result.model->meshes[0].primitives[1].materialIndex == 1);
};

auto tObjTexture = test("ObjImporter/mapKdLoadsAnSrgbColourTexture") = []
{
    constexpr std::uint8_t onePixelPng[] {
        137, 80, 78,  71,  13,  10,  26, 10, 0,  0,  0,   13,  73, 72,
        68,  82, 0,   0,   0,   1,   0,  0,  0,  1,  8,   6,   0,  0,
        0,   31, 21,  196, 137, 0,   0,  0,  13, 73, 68,  65,  84, 120,
        156, 99, 184, 153, 170, 208, 0,  0,  5,  88, 1,   223, 51, 188,
        104, 32, 0,   0,   0,   0,   73, 69, 78, 68, 174, 66,  96, 130,
    };

    auto folder = TemporaryFile {};
    check(Files::createDirectories(folder.path() / "textures"));
    Files::writeFile(folder.path() / "textures" / "paint.png",
                     Span<const std::uint8_t> {onePixelPng});
    Files::writeFile(folder.path() / "scene.mtl",
                     "newmtl A\nmap_Kd textures/paint.png\n"
                     "newmtl B\nmap_Kd textures/paint.png\n");
    Files::writeFile(folder.path() / "scene.obj",
                     std::string {"mtllib scene.mtl\n"} + std::string {unitQuad}
                         + "usemtl A\nf 1 2 3\nusemtl B\nf 1 3 4\n");

    auto result = importObj(folder.path() / "scene.obj");

    check(result.model.has_value(), result.error);
    const auto& model = *result.model;
    check(model.images.size() == 1, "one image shared by both materials");
    check(model.images[0].width == 1 && model.images[0].name == "paint.png");
    check(model.textures.size() == 2 && model.samplers.size() == 1);

    const auto& slot = model.materials[0].baseColourTexture;
    check(slot.textureIndex == 0 && slot.srgb);
    check(model.textures[slot.textureIndex].imageIndex == 0);
};

auto tObjMissingMtl = test("ObjImporter/missingMaterialLibraryIsAWarning") = []
{
    auto result =
        importObjText("mtllib nowhere.mtl\n" + std::string {unitQuad} + "f 1 2 3\n");

    check(result.model.has_value(), result.error);
    check(hasWarningContaining(*result.model, "nowhere.mtl"));
    check(onlyPrimitive(*result.model).materialIndex == 0);
    check(result.model->materials[0].name == "Default");
};

auto tObjBadIndex = test("ObjImporter/outOfRangeIndexIsAnError") = []
{
    auto result = importObjText("v 0 0 0\nf 1 2 3\n");

    check(!result.model.has_value());
    check(result.error.find("line 2") != std::string::npos, result.error);
};

auto tObjNoFaces = test("ObjImporter/fileWithoutFacesIsAnError") = []
{
    auto result = importObjText(std::string {unitQuad} + "l 1 2\n");

    check(!result.model.has_value());
    check(!result.error.empty());
};

auto tObjDispatch = test("ObjImporter/importModelReadsObjFiles") = []
{
    auto file = TemporaryFile {".obj"};
    Files::writeFile(file.path(), std::string {unitQuad} + "f 1 2 3\r\n");

    auto result = importModel(file.path());
    check(result.model.has_value(), result.error);

    auto missing = importModel(FilePath {"no such folder"} / "missing.obj");
    check(!missing.model.has_value() && !missing.error.empty());

    auto unknown = importModel("notes.txt");
    check(!unknown.model.has_value() && !unknown.error.empty());
};
