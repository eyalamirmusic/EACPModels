#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <cstdint>
#include <string>

using namespace nano;
using eacp::TemporaryFile;
namespace Base64 = eacp::Base64;
namespace Files = eacp::Files;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
void appendWord(std::string& data, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8)
        data.push_back(static_cast<char>((value >> shift) & 255));
}

// Interleaved float positions and normalised byte UVs, then a sparse colour
// override for vertex 1. Each UV has two nonzero padding bytes.
const std::uint8_t triangle[] {
    0,   0,  0, 0, 0, 0, 0, 0,   0,  0,   0, 0,  0,  0, 42,  42, 0,  0,   128,
    63,  0,  0, 0, 0, 0, 0, 0,   0,  255, 0, 42, 42, 0, 0,   0,  0,  0,   0,
    128, 63, 0, 0, 0, 0, 0, 255, 42, 42,  1, 0,  0,  0, 255, 0,  85, 255,
};

std::string_view binary()
{
    return {reinterpret_cast<const char*>(triangle), sizeof(triangle)};
}

std::string document(const std::string& uri = {})
{
    auto json = std::string(R"({
        "asset":{"version":"2.0"},
        "scene":0,"scenes":[{"nodes":[0]}],
        "nodes":[{"translation":[3,0,0],"children":[1]},
                 {"mesh":0,"scale":[-2,2,2]}],
        "meshes":[{"primitives":[{"attributes":{
            "POSITION":0,"TEXCOORD_0":1,"COLOR_0":2},"material":0}]}],
        "materials":[{"normalTexture":{"index":0}}],
        "textures":[{"source":0}],
        "images":[{"uri":"data:image/png;base64,)");
    json += "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk"
            "+A8AAQUBAScY42YAAAAASUVORK5CYII=";
    json += R"("}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,
             "min":[0,0,0],"max":[1,1,0]},
            {"bufferView":0,"byteOffset":12,"componentType":5121,
             "type":"VEC2","count":3,"normalized":true},
            {"componentType":5121,"type":"VEC4","count":3,"normalized":true,
             "sparse":{"count":1,"indices":{"bufferView":1,"componentType":5121},
                       "values":{"bufferView":2}}}],
        "bufferViews":[
            {"buffer":0,"byteLength":48,"byteStride":16},
            {"buffer":0,"byteLength":1,"byteOffset":48},
            {"buffer":0,"byteLength":4,"byteOffset":52}],
        "buffers":[{"byteLength":56)";
    if (!uri.empty())
        json += ",\"uri\":\"" + uri + "\"";
    return json + "}]}";
}

std::string glb()
{
    auto json = document();
    while (json.size() % 4 != 0)
        json += ' ';

    auto file = std::string("glTF");
    appendWord(file, 2);
    appendWord(file, static_cast<std::uint32_t>(28 + json.size() + binary().size()));
    appendWord(file, static_cast<std::uint32_t>(json.size()));
    file += "JSON";
    file += json;
    appendWord(file, sizeof(triangle));
    file.append("BIN\0", 4);
    file += binary();
    return file;
}

void checkRejected(std::string_view data)
{
    auto result = importGltf(asBytes(data));
    check(!result.model.has_value());
    check(!result.error.empty());
}
} // namespace

auto tGlbGeometry = test("GltfImporter/glbGeometry") = []
{
    auto result = importGltf(asBytes(glb()));
    check(result.error.empty());
    check(result.model.has_value());
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.bounds.minimum == Vec3 {1, 0, 0});
    check(model.bounds.maximum == Vec3 {3, 2, 0});
    check(model.nodes.size() == 2);
    if (model.nodes.size() == 2)
        check(model.nodes[1].parent == 0);

    check(model.meshes.size() == 1);
    if (model.meshes.size() != 1)
        return;
    const auto& mesh = model.meshes[0];
    check(mesh.bounds.maximum == Vec3 {1, 1, 0});
    check(mesh.primitives.size() == 1);
    if (mesh.primitives.size() != 1)
        return;

    const auto& primitive = mesh.primitives[0];
    check(primitive.indices.size() == 3);
    check(primitive.vertices.size() == 3);
    if (primitive.vertices.size() != 3)
        return;
    const auto& vertices = primitive.vertices;
    check(vertices[0].colour == Vec4 {});
    check(vertices[1].colour == Vec4 {1, 0, 1.f / 3, 1});
    check(vertices[1].uv0 == Vec2 {1, 0});
    check(vertices[2].uv0 == Vec2 {0, 1});
    for (const auto& vertex: vertices)
    {
        check(vertex.normal == Vec3 {0, 0, 1});
        check(vertex.tangent == Vec4 {1, 0, 0, 1});
    }
};

auto tDetailTangents = test("GltfImporter/detailMapAloneGetsTangents") = []
{
    auto tangentsWith = [](std::string_view material)
    {
        constexpr auto original =
            std::string_view {R"({"normalTexture":{"index":0}})"};
        auto json = document("data:application/octet-stream;base64,"
                             + Base64::encode(binary()));
        json.replace(json.find(original), original.size(), material);

        auto tangents = Vector<Vec4> {};
        if (auto model = importDocument(json))
            for (const auto& vertex: model->meshes[0].primitives[0].vertices)
                tangents.add(vertex.tangent);
        check(tangents.size() == 3);
        return tangents;
    };

    for (const auto& tangent: tangentsWith(R"({"extensions":{
             "EACP_materials_detail":{"detailNormalTexture":{"index":0}}}})"))
        check(tangent == Vec4 {1, 0, 0, 1}, "a detail map needs tangents");

    for (const auto& tangent: tangentsWith("{}"))
        check(tangent == Vec4 {}, "no map, no tangents");
};

auto tGltfDataUri = test("GltfImporter/dataUri") = []
{
    auto json =
        document("data:application/octet-stream;base64," + Base64::encode(binary()));
    auto result = importGltf(asBytes(json));
    check(result.model.has_value());
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.images.size() == 1);
    if (model.images.size() == 1)
    {
        check(model.images[0].width == 1);
        check(model.images[0].height == 1);
        check(model.images[0].rgba.size() == 4);
    }
    check(model.materials.size() == 1);
    if (model.materials.size() == 1)
        check(model.materials[0].normalTexture.textureIndex == 0);
};

auto tGltfExternal = test("GltfImporter/externalBuffer") = []
{
    auto source = TemporaryFile(".gltf");
    auto buffer = TemporaryFile(".bin");
    Files::writeFile(source.path(), document(buffer.path().fileName()));
    const auto& path = source.path();
    auto missing = importGltf(path);
    check(!missing.model.has_value());
    check(!missing.error.empty());

    Files::writeFile(buffer.path(), binary());
    auto loaded = importGltf(path);
    check(loaded.model.has_value());
    if (loaded.model)
        check(loaded.model->bounds.maximum == Vec3 {3, 2, 0});
};

auto tExternalDirectory = test("GltfImporter/externalDirectory") = []
{
    auto root = TemporaryFile();
    auto models = root.path() / "models";
    check(Files::createDirectories(models));
    Files::writeFile(root.path() / "mesh.bin", binary());
    auto json = document("%2e%2e/mesh.bin");
    auto result = importGltf(asBytes(json), models);
    check(!result.model.has_value());
    check(!result.error.empty());

    Files::writeFile(models / "mesh data.bin", binary());
    json = document("mesh%20data.bin");
    result = importGltf(asBytes(json), models);
    check(result.model.has_value(), result.error);
};

auto tGltfMalformed = test("GltfImporter/malformed") = []
{
    checkRejected("");
    checkRejected("{");
    auto file = glb();
    for (auto n = size_t {}; n < file.size(); ++n)
        checkRejected(std::string_view(file).substr(0, n));

    auto json =
        document("data:application/octet-stream;base64," + Base64::encode(binary()));
    json.replace(json.find("\"count\":3"), 9, "\"count\":4");
    checkRejected(json);
};

auto tExtensions = test("GltfImporter/extensions") = []
{
    auto result = importGltf(asBytes(R"({
        "asset":{"version":"2.0"},
        "extensionsUsed":["KHR_lights_punctual","VENDOR_optional"],
        "extensions":{"KHR_lights_punctual":{"lights":[{"type":"point","intensity":2}]}},
        "cameras":[{"type":"perspective","perspective":{"yfov":1,"znear":0.1}}],
        "nodes":[{"camera":0,"extensions":{"KHR_lights_punctual":{"light":0}}}]
    })"));
    check(result.model.has_value());
    if (result.model)
    {
        const auto& model = *result.model;
        check(model.warnings.size() == 1);
        check(model.nodes.size() == 1 && model.nodes[0].lightIndex == 0
              && model.nodes[0].cameraIndex == 0);
        check(model.lights.size() == 1 && model.lights[0].intensity == 2);
        check(model.cameras.size() == 1
              && std::holds_alternative<Perspective>(model.cameras[0].projection));
    }
    checkRejected(
        R"({"asset":{"version":"2.0"},"extensionsRequired":["VENDOR_unknown"]})");
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
auto tBoxSample = test("Khronos/Box") = []
{
    auto result = importGltf(EACP_MODELS_SAMPLE_DIRECTORY "/Box.glb");
    check(result.model.has_value(), result.error);
    if (result.model)
    {
        check(length(result.model->bounds.minimum - Vec3 {-0.5f, -0.5f, -0.5f})
              < 1e-6f);
        check(length(result.model->bounds.maximum - Vec3 {0.5f, 0.5f, 0.5f})
              < 1e-6f);
    }
};

auto tAvocadoSample = test("Khronos/Avocado") = []
{
    auto result = importGltf(EACP_MODELS_SAMPLE_DIRECTORY "/Avocado.glb");
    check(result.model.has_value(), result.error);
    if (result.model)
    {
        const auto& model = *result.model;
        check(!model.bounds.empty());
        check(model.images.size() == 3);
        check(model.materials.size() == 1);
        if (!model.materials.empty())
        {
            check(model.materials[0].baseColourTexture.srgb);
            check(!model.materials[0].normalTexture.srgb);
        }
    }
};
#endif
