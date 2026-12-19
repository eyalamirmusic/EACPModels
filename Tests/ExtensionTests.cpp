#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Base64.h>
#include <eacp/Core/Utils/Files.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
namespace Base64 = eacp::Base64;
namespace Files = eacp::Files;

namespace
{
Span<const std::uint8_t> bytesOf(std::string_view data)
{
    return {reinterpret_cast<const std::uint8_t*>(data.data()), data.size()};
}

template <typename T>
void append(std::string& data, T value)
{
    auto raw = Array<char, sizeof(T)> {};
    std::memcpy(raw.data(), &value, sizeof(T));
    data.append(raw.data(), sizeof(T));
}

std::string dataUri(std::string_view data)
{
    return "data:application/octet-stream;base64," + Base64::encode(data);
}

bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

bool hasWarning(const Model& model, std::string_view warning)
{
    return std::find(model.warnings.begin(), model.warnings.end(), warning)
           != model.warnings.end();
}

bool near(const Vec3& a, const Vec3& b, float tolerance)
{
    return length(a - b) <= tolerance;
}

// One triangle of ushort positions (padded to 8 bytes each) and byte normals
// (padded to 4), as KHR_mesh_quantization lays them out.
std::string quantizedTriangle(int normalComponentType, std::string_view extensions)
{
    auto data = std::string {};
    for (auto corner: {Array<std::uint16_t, 3> {0, 0, 0},
                       Array<std::uint16_t, 3> {1, 0, 0},
                       Array<std::uint16_t, 3> {0, 1, 0}})
    {
        for (auto value: corner)
            append(data, value);
        append(data, std::uint16_t {0});
    }
    for (int i = 0; i < 3; ++i)
        for (auto value: {0, 0, 100, 0})
            append(data, static_cast<std::int8_t>(value));

    return R"({"asset":{"version":"2.0"},)" + std::string(extensions) + R"(
        "scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1}}]}],
        "accessors":[
            {"bufferView":0,"componentType":5123,"type":"VEC3","count":3,
             "min":[0,0,0],"max":[1,1,0]},
            {"bufferView":1,"componentType":)"
           + std::to_string(normalComponentType)
           + R"(,"normalized":true,"type":"VEC3","count":3}],
        "bufferViews":[{"buffer":0,"byteLength":24,"byteStride":8},
                       {"buffer":0,"byteOffset":24,"byteLength":12,"byteStride":4}],
        "buffers":[{"byteLength":36,"uri":")"
           + dataUri(data) + R"("}]})";
}

constexpr auto quantizationRequired =
    R"("extensionsUsed":["KHR_mesh_quantization"],
       "extensionsRequired":["KHR_mesh_quantization"],)";

// A compressed POSITION view into a fallback buffer. extraView adds an
// uncompressed view of the fallback buffer, which no file may have.
std::string meshoptDocument(std::string_view compressed,
                            int compressedLength,
                            bool extraView = false)
{
    auto json = std::string(R"({"asset":{"version":"2.0"},
        "extensionsUsed":["EXT_meshopt_compression"],
        "extensionsRequired":["EXT_meshopt_compression"],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3",
                      "count":3}],
        "bufferViews":[{"buffer":1,"byteLength":36,"extensions":{
            "EXT_meshopt_compression":{"buffer":0,"byteLength":)");
    json += std::to_string(compressedLength);
    json += R"(,"byteStride":12,"count":3,"mode":"ATTRIBUTES"}}})";
    if (extraView)
        json += R"(,{"buffer":1,"byteLength":12})";
    json += R"(],
        "buffers":[{"byteLength":)";
    json += std::to_string(compressed.size()) + R"(,"uri":")" + dataUri(compressed);
    json += R"("},{"byteLength":36,"extensions":{
            "EXT_meshopt_compression":{"fallback":true}}}]})";
    return json;
}

// One triangle drawn three times by EXT_mesh_gpu_instancing: translations
// (float), rotations (normalised short) and a custom _ID the importer skips.
std::string instancedDocument()
{
    auto data = std::string {};
    for (auto value: {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f})
        append(data, value);
    for (auto value: {0.f, 0.f, 0.f, 5.f, 0.f, 0.f, 0.f, 0.f, -4.f})
        append(data, value);
    for (int i = 0; i < 3; ++i)
        for (auto value: {0, 0, i == 1 ? 32767 : 0, i == 1 ? 0 : 32767})
            append(data, static_cast<std::int16_t>(value));
    for (auto value: {7.f, 8.f, 9.f})
        append(data, value);

    return R"({"asset":{"version":"2.0"},
        "extensionsUsed":["EXT_mesh_gpu_instancing"],
        "scene":0,"scenes":[{"nodes":[0]}],
        "nodes":[{"mesh":0,"translation":[0,0,1],"extensions":{
            "EXT_mesh_gpu_instancing":{"attributes":{
                "TRANSLATION":1,"ROTATION":2,"_ID":3}}}}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,
             "min":[0,0,0],"max":[1,1,0]},
            {"bufferView":0,"byteOffset":36,"componentType":5126,"type":"VEC3",
             "count":3},
            {"bufferView":1,"componentType":5122,"normalized":true,
             "type":"VEC4","count":3},
            {"bufferView":2,"componentType":5126,"type":"SCALAR","count":3}],
        "bufferViews":[{"buffer":0,"byteLength":72},
                       {"buffer":0,"byteOffset":72,"byteLength":24},
                       {"buffer":0,"byteOffset":96,"byteLength":12}],
        "buffers":[{"byteLength":108,"uri":")"
           + dataUri(data) + R"("}]})";
}

std::string extensionDocument(std::string_view extension, bool required)
{
    auto name = "\"" + std::string(extension) + "\"";
    auto json = R"({"asset":{"version":"2.0"},"extensionsUsed":[)" + name + "]";
    if (required)
        json += R"(,"extensionsRequired":[)" + name + "]";
    return json + "}";
}
} // namespace

auto tQuantizedTriangle = test("Quantization/positionsAndNormals") = []
{
    auto result = importGltf(bytesOf(quantizedTriangle(5120, quantizationRequired)));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(model.warnings.empty());
    check(model.bounds.maximum == Vec3 {1, 1, 0});

    const auto& vertices = model.meshes[0].primitives[0].vertices;
    check(vertices.size() == 3);
    if (vertices.size() != 3)
        return;
    check(vertices[1].position == Vec3 {1, 0, 0});
    check(vertices[2].position == Vec3 {0, 1, 0});
    for (const auto& vertex: vertices)
        check(near(vertex.normal, {0, 0, 1}, 1e-6f), "renormalised byte normal");
};

auto tQuantizedUndeclared = test("Quantization/undeclaredWarns") = []
{
    auto result = importGltf(bytesOf(quantizedTriangle(5120, "")));
    check(result.model.has_value(), result.error);
    if (result.model)
        check(
            hasWarning(*result.model,
                       "Quantized vertex attributes without KHR_mesh_quantization"));
};

auto tQuantizedInvalid = test("Quantization/unsignedNormalRejected") = []
{
    auto result = importGltf(bytesOf(quantizedTriangle(5121, quantizationRequired)));
    check(!result.model.has_value());
    check(result.error == "Invalid vertex attribute format", result.error);
};

auto tMeshoptCorrupt = test("Meshopt/corruptDataFails") = []
{
    auto zeros = std::string(16, '\0');
    auto result = importGltf(bytesOf(meshoptDocument(zeros, 16)));
    check(!result.model.has_value());
    check(result.error == "Corrupt meshopt compressed data", result.error);
};

auto tMeshoptOutOfRange = test("Meshopt/sourceOutOfRangeFails") = []
{
    auto zeros = std::string(16, '\0');
    auto result = importGltf(bytesOf(meshoptDocument(zeros, 64)));
    check(!result.model.has_value());
    check(contains(result.error, "out of range"), result.error);
};

auto tMeshoptFallbackRead = test("Meshopt/uncompressedFallbackViewFails") = []
{
    auto zeros = std::string(16, '\0');
    auto result = importGltf(bytesOf(meshoptDocument(zeros, 16, true)));
    check(!result.model.has_value());
    check(contains(result.error, "fallback"), result.error);
};

auto tInstancingInline = test("Instancing/transformsAndBounds") = []
{
    auto result = importGltf(bytesOf(instancedDocument()));
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    check(hasWarning(model, "Ignored instance attribute: _ID"));
    check(model.nodes.size() == 1);
    const auto& instances = model.nodes[0].instances;
    check(instances.size() == 3);
    if (instances.size() != 3)
        return;

    check(instances[1].translation == Vec3 {5, 0, 0});
    check(instances[2].translation == Vec3 {0, 0, -4});
    check(std::abs(instances[1].rotation.z - 1.f) < 1e-6f, "180 degrees about z");
    check(std::abs(instances[0].rotation.w - 1.f) < 1e-6f);

    // The node lifts everything to z = 1; instance 1 turns its triangle to
    // the -x, -y quadrant around x = 5; instance 2 moves back to z = -3.
    check(near(model.bounds.minimum, {0, -1, -3}, 1e-5f));
    check(near(model.bounds.maximum, {5, 1, 1}, 1e-5f));

    auto posed = posedBounds(model, restPose(model));
    check(near(posed.minimum, model.bounds.minimum, 1e-5f));
    check(near(posed.maximum, model.bounds.maximum, 1e-5f));
};

auto tUnsupportedCompression = test("Extensions/byDemandReportedCleanly") = []
{
    for (auto extension: {"KHR_draco_mesh_compression", "EXT_texture_webp"})
    {
        auto required = importGltf(bytesOf(extensionDocument(extension, true)));
        check(!required.model.has_value());
        check(contains(required.error, "Unsupported required extension"));
        check(contains(required.error, extension), required.error);
        check(contains(required.error, "not supported"), required.error);

        auto optional = importGltf(bytesOf(extensionDocument(extension, false)));
        check(optional.model.has_value(), optional.error);
        if (optional.model)
            check(hasWarning(*optional.model,
                             "Ignored extension: " + std::string(extension)));
    }

    for (auto extension: {"KHR_mesh_quantization",
                          "EXT_meshopt_compression",
                          "KHR_meshopt_compression",
                          "EXT_mesh_gpu_instancing",
                          "KHR_materials_unlit",
                          "KHR_materials_emissive_strength",
                          "KHR_materials_ior",
                          "KHR_materials_specular",
                          "KHR_materials_clearcoat",
                          "KHR_materials_transmission",
                          "KHR_materials_volume",
                          "KHR_texture_basisu",
                          "KHR_xmp_json_ld"})
    {
        auto result = importGltf(bytesOf(extensionDocument(extension, true)));
        check(result.model.has_value(), result.error);
        if (result.model)
            check(result.model->warnings.empty());
    }
};

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
namespace
{
std::optional<Model> loadModel(const FilePath& path)
{
    auto result = importGltf(path);
    check(result.model.has_value(), result.error);
    check(result.error.empty(), result.error);

    if (result.model)
        check(result.model->warnings.empty(), "imports without warnings");

    return result.model;
}

std::optional<Model> loadSampleModel(std::string_view relativePath)
{
    return loadModel(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / relativePath);
}

struct WorldVertex
{
    Vec3 position;
    Vec3 normal;
    Vec3 tangent;
    float handedness = 1.f;
    Vec2 uv;
    Vector<Vec3> deltas;
};

Vec2 transformedUv(const Model& model, const Primitive& primitive, Vec2 uv)
{
    if (primitive.materialIndex < 0)
        return uv;

    const auto& transform =
        model.materials[primitive.materialIndex].baseColourTexture.transform;
    return {uv.x * transform.scale.x + transform.offset.x,
            uv.y * transform.scale.y + transform.offset.y};
}

// Every vertex of the default scene in world space, with its morph deltas.
Vector<WorldVertex> worldVertices(const Model& model)
{
    auto result = Vector<WorldVertex> {};

    visitSceneNodes(
        model,
        [&](int nodeIndex, const Mat4& world)
        {
            auto meshIndex = model.nodes[nodeIndex].meshIndex;
            if (meshIndex < 0)
                return;

            for (const auto& primitive: model.meshes[meshIndex].primitives)
                for (int i = 0; i < primitive.vertices.size(); ++i)
                {
                    const auto& vertex = primitive.vertices[i];
                    auto& out = result.emplace_back();
                    out.position = transformPoint(world, vertex.position);
                    out.normal = normalize(transformDirection(world, vertex.normal));
                    out.tangent =
                        normalize(transformDirection(world, vertex.tangent.xyz()));
                    out.handedness = vertex.tangent.w;
                    out.uv = transformedUv(model, primitive, vertex.uv0);
                    for (const auto& target: primitive.morphTargets)
                        out.deltas.add(
                            transformDirection(world, target.positions[i]));
                }
        });

    return result;
}

// The float vertex a quantised one came from: gltfpack reorders vertices.
const WorldVertex& closest(const Vector<WorldVertex>& candidates,
                           const WorldVertex& vertex)
{
    auto best = 0;
    auto bestDistance = std::numeric_limits<float>::max();

    for (int i = 0; i < candidates.size(); ++i)
    {
        const auto& candidate = candidates[i];
        auto distance = length(candidate.position - vertex.position)
                        + length(candidate.normal - vertex.normal)
                        + length(candidate.uv - vertex.uv);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = i;
        }
    }

    return candidates[best];
}

struct Deviation
{
    float position = 0.f;
    float normal = 0.f;
    float tangent = 0.f;
    float uv = 0.f;
    float delta = 0.f;
    bool handednessAgrees = true;
};

Deviation deviation(const Model& quantized, const Model& reference)
{
    auto result = Deviation {};
    auto candidates = worldVertices(reference);

    for (const auto& vertex: worldVertices(quantized))
    {
        const auto& match = closest(candidates, vertex);
        result.position =
            std::max(result.position, length(match.position - vertex.position));
        result.normal =
            std::max(result.normal, length(match.normal - vertex.normal));
        result.tangent =
            std::max(result.tangent, length(match.tangent - vertex.tangent));
        result.uv = std::max(result.uv, length(match.uv - vertex.uv));
        result.handednessAgrees =
            result.handednessAgrees
            && (match.handedness < 0) == (vertex.handedness < 0);
        for (int t = 0; t < std::min(match.deltas.size(), vertex.deltas.size()); ++t)
            result.delta =
                std::max(result.delta, length(match.deltas[t] - vertex.deltas[t]));
    }

    return result;
}

int indexCount(const Model& model)
{
    auto count = 0;
    for (const auto& mesh: model.meshes)
        for (const auto& primitive: mesh.primitives)
            count += primitive.indices.size();
    return count;
}

bool boundsNear(const Bounds& a, const Bounds& b, float tolerance)
{
    return near(a.minimum, b.minimum, tolerance)
           && near(a.maximum, b.maximum, tolerance);
}

// Filters re-quantise normals (octahedral) and colours (YCoCg) to 8 or 16
// bits, so those differ from the plain stream by up to a few 8-bit steps.
struct Tolerance
{
    float position = 0.f;
    float attribute = 0.f;
};

bool verticesNear(const Primitive& a, const Primitive& b, Tolerance tolerance)
{
    if (a.vertices.size() != b.vertices.size())
        return false;

    for (int i = 0; i < a.vertices.size(); ++i)
    {
        const auto& x = a.vertices[i];
        const auto& y = b.vertices[i];
        if (!near(x.position, y.position, tolerance.position)
            || !near(x.normal, y.normal, tolerance.attribute)
            || length(x.colour - y.colour) > tolerance.attribute)
            return false;
    }

    return true;
}

// Index codecs may rotate a triangle's corners, keeping its winding.
Vector<Array<std::uint32_t, 3>> canonicalTriangles(const Primitive& primitive)
{
    auto triangles = Vector<Array<std::uint32_t, 3>> {};
    const auto& indices = primitive.indices;

    for (int i = 0; i + 2 < indices.size(); i += 3)
    {
        auto triangle =
            Array<std::uint32_t, 3> {indices[i], indices[i + 1], indices[i + 2]};
        while (triangle[0] != std::min({triangle[0], triangle[1], triangle[2]}))
            std::rotate(triangle.begin(), triangle.begin() + 1, triangle.end());
        triangles.add(triangle);
    }

    return triangles;
}

bool primitivesMatch(const Primitive& a, const Primitive& b, Tolerance tolerance)
{
    return verticesNear(a, b, tolerance)
           && canonicalTriangles(a) == canonicalTriangles(b);
}

bool meshesMatch(const Mesh& a, const Mesh& b, Tolerance tolerance = {})
{
    if (a.primitives.size() != b.primitives.size()
        || !boundsNear(a.bounds, b.bounds, tolerance.position))
        return false;

    for (int i = 0; i < a.primitives.size(); ++i)
        if (!primitivesMatch(a.primitives[i], b.primitives[i], tolerance))
            return false;

    return true;
}

const AnimationSampler* samplerFor(const Model& model, int nodeIndex)
{
    for (const auto& animation: model.animations)
        for (const auto& channel: animation.channels)
            if (channel.nodeIndex == nodeIndex)
                return &animation.samplers[channel.samplerIndex];

    return nullptr;
}

bool samplersNear(const AnimationSampler& a,
                  const AnimationSampler& b,
                  float tolerance)
{
    if (a.times != b.times || a.values.size() != b.values.size())
        return false;

    for (int i = 0; i < a.values.size(); ++i)
        if (std::abs(a.values[i] - b.values[i]) > tolerance)
            return false;

    return true;
}

FilePath meshoptCubes(std::string_view fileName)
{
    return FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / "MeshoptCubeTest" / fileName;
}
} // namespace

// Row 0 of MeshoptCubeTest is uncompressed; rows 1-4 hold the same cubes
// through INDICES, TRIANGLES, filtered and version 1 encodings. Column 4's
// rotation keys are quaternion-filtered in rows 3 and 4.
auto tMeshoptRows = test("Meshopt/compressedRowsMatchUncompressed") = []
{
    auto model = loadModel(meshoptCubes("MeshoptCubeTest-Meshopt.gltf"));
    if (!model)
        return;

    check(model->meshes.size() == 35);
    check(model->nodes.size() == 35);
    if (model->meshes.size() != 35 || model->nodes.size() != 35)
        return;

    constexpr auto firstCube = 10;
    for (int row = 1; row < 5; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            const auto& reference = model->meshes[firstCube + column];
            const auto& decoded = model->meshes[firstCube + row * 5 + column];
            check(meshesMatch(decoded, reference, {2e-3f, 4e-2f}), decoded.name);
            check(boundsNear(
                      decoded.bounds, {{-.5f, -.5f, -.5f}, {.5f, .5f, .5f}}, 1e-3f),
                  decoded.name);
        }

        const auto* reference = samplerFor(*model, firstCube + 4);
        const auto* decoded = samplerFor(*model, firstCube + row * 5 + 4);
        check(reference != nullptr && decoded != nullptr);
        if (reference && decoded)
            check(samplersNear(*decoded, *reference, 1e-3f), "rotation keys");
    }
};

// The optional variant decodes the same buffer as the required one, so no
// fallback data (left out of the test assets) is ever read.
auto tMeshoptOptional = test("Meshopt/optionalVariantSkipsFallback") = []
{
    auto required = loadModel(meshoptCubes("MeshoptCubeTest-Meshopt.gltf"));
    auto optional = loadModel(meshoptCubes("MeshoptCubeTest.gltf"));
    if (!required || !optional)
        return;

    check(optional->bounds == required->bounds);
    check(optional->meshes.size() == required->meshes.size());
    for (int i = 0; i < std::min(optional->meshes.size(), required->meshes.size());
         ++i)
        check(meshesMatch(optional->meshes[i], required->meshes[i]),
              optional->meshes[i].name);
};

auto tMeshoptExtName = test("Meshopt/extAndKhrNamesAgree") = []
{
    auto path = meshoptCubes("MeshoptCubeTest-Meshopt.gltf");
    auto json = Files::readFile(path);
    check(!json.empty());

    for (auto at = json.find("KHR_meshopt_compression"); at != std::string::npos;
         at = json.find("KHR_meshopt_compression", at))
        json.replace(at, 3, "EXT");

    auto ext = importGltf(bytesOf(json), path.parentDirectory());
    auto khr = loadModel(path);
    check(ext.model.has_value(), ext.error);
    if (!ext.model || !khr)
        return;

    check(ext.model->bounds == khr->bounds);
    for (int i = 0; i < std::min(ext.model->meshes.size(), khr->meshes.size()); ++i)
        check(meshesMatch(ext.model->meshes[i], khr->meshes[i]));
};

auto tQuantizedAvocado = test("Quantization/avocadoMatchesFloat") = []
{
    auto quantized = loadSampleModel("Avocado-Quantized/Avocado.gltf");
    auto reference = loadSampleModel("Avocado.glb");
    if (!quantized || !reference)
        return;

    check(indexCount(*quantized) == indexCount(*reference));
    check(boundsNear(quantized->bounds, reference->bounds, 1e-5f));

    auto error = deviation(*quantized, *reference);
    check(error.position < 1e-5f, "positions within the quantisation step");
    check(error.normal < 1e-2f, "byte normals");
    check(error.tangent < 1e-2f, "byte tangents");
    check(error.handednessAgrees);
    check(error.uv < 1e-3f, "ushort UVs through KHR_texture_transform");
};

auto tQuantizedMorphCube = test("Quantization/morphTargetsMatchFloat") = []
{
    auto quantized =
        loadSampleModel("AnimatedMorphCube-Quantized/AnimatedMorphCube.gltf");
    auto reference = loadSampleModel("AnimatedMorphCube.glb");
    if (!quantized || !reference)
        return;

    check(indexCount(*quantized) == indexCount(*reference));
    check(boundsNear(quantized->bounds, reference->bounds, 1e-3f));
    check(boundsNear(
        animationBounds(*quantized, 0), animationBounds(*reference, 0), 2e-3f));

    auto error = deviation(*quantized, *reference);
    check(error.position < 1e-3f);
    check(error.normal < 1e-2f);
    check(error.delta < 1e-3f, "short morph deltas");
};

auto tSimpleInstancing = test("Instancing/simpleInstancing") = []
{
    auto model = loadSampleModel("SimpleInstancing.glb");
    if (!model)
        return;

    check(model->nodes.size() == 1);
    if (model->nodes.empty())
        return;

    const auto& instances = model->nodes[0].instances;
    check(instances.size() == 125);
    if (instances.size() != 125)
        return;

    check(instances[0].translation == Vec3 {});
    check(instances[0].scale == Vec3 {1, 1, 1});
    check(near(instances[124].translation, {10, 10, 10}, 1e-5f));
    check(near(instances[124].scale, {2, 2, 2}, 1e-5f));
    check(std::abs(instances[124].rotation.w - 0.5f) < 1e-5f);

    auto expected = Bounds {{-1.6666667f, -1.6666667f, -1.6666667f},
                            {12.7317073f, 12.7317073f, 12.7317073f}};
    check(boundsNear(model->bounds, expected, 1e-3f));
    check(boundsNear(posedBounds(*model, restPose(*model)), expected, 1e-3f));
};
#endif
