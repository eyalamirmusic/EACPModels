#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Base64.h>

#include <cmath>
#include <string>
#include <string_view>

using namespace nano;
using namespace EACPModels;
namespace Base64 = eacp::Base64;

namespace
{
Span<const std::uint8_t> bytesOf(std::string_view text)
{
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

void appendFloat(std::string& data, float value)
{
    data.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

// Two triangles: the first three corners are also the coarse level's one.
std::string makeTwoTriangleBuffer()
{
    auto data = std::string {};

    for (auto value: {0.f,
                      0.f,
                      0.f,
                      1.f,
                      0.f,
                      0.f,
                      0.f,
                      1.f,
                      0.f,
                      1.f,
                      0.f,
                      0.f,
                      1.f,
                      1.f,
                      0.f,
                      0.f,
                      1.f,
                      0.f})
        appendFloat(data, value);

    return data;
}

std::string makeLevelOfDetailDocument(const std::string& lodIds,
                                      const std::string& baseNodeExtras)
{
    auto uri = "data:application/octet-stream;base64,"
               + Base64::encode(makeTwoTriangleBuffer());

    return R"({
        "asset":{"version":"2.0"},
        "extensionsUsed":["MSFT_lod"],
        "scene":0,"scenes":[{"nodes":[0]}],
        "nodes":[{"name":"Quad","mesh":0,
                  "extensions":{"MSFT_lod":{"ids":)"
           + lodIds + "}}" + baseNodeExtras + R"(},
                 {"name":"Quad_LOD1","mesh":1}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]},
                  {"primitives":[{"attributes":{"POSITION":1}}]}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"type":"VEC3","count":6,
             "min":[0,0,0],"max":[1,1,0]},
            {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,
             "min":[0,0,0],"max":[1,1,0]}],
        "bufferViews":[{"buffer":0,"byteLength":72}],
        "buffers":[{"byteLength":72,"uri":")"
           + uri + R"("}]})";
}

ImportResult importLevelOfDetailDocument(const std::string& lodIds,
                                         const std::string& baseNodeExtras)
{
    auto document = makeLevelOfDetailDocument(lodIds, baseNodeExtras);
    return importGltf(bytesOf(document));
}

bool isNear(float a, float b, float tolerance = 1e-5f)
{
    return std::fabs(a - b) < tolerance;
}

LevelOfDetailChain makeChainWithShares()
{
    auto chain = LevelOfDetailChain {};
    chain.nodeIndex = 0;
    chain.levels.add(DetailLevel {0, 0, 1.f});
    chain.levels.add(DetailLevel {1, 1, 0.5f});
    chain.levels.add(DetailLevel {2, 2, 0.25f});
    return chain;
}

int countSceneNodes(const Model& model)
{
    auto count = 0;
    visitSceneNodes(model, [&](int, const Mat4&) { ++count; });
    return count;
}

Primitive makeSphereWithMorphTarget()
{
    auto sphere = makeUvSphere({.segments = 48, .rings = 24});
    auto& target = sphere.morphTargets.emplace_back();

    for (const auto& vertex: sphere.vertices)
        target.positions.add(vertex.normal * 0.1f);

    return sphere;
}

Model makeSphereModel()
{
    auto model = Model {};
    auto& mesh = model.meshes.emplace_back();
    mesh.name = "Sphere";
    mesh.primitives.add(makeUvSphere({.segments = 48, .rings = 24}));
    mesh.bounds = mesh.primitives[0].bounds;

    auto& node = model.nodes.emplace_back();
    node.name = "Sphere";
    node.meshIndex = 0;
    model.scenes.emplace_back().roots.add(0);
    model.defaultScene = 0;
    return model;
}

bool boundsMatch(const Bounds& a, const Bounds& b, float tolerance)
{
    return length(a.minimum - b.minimum) < tolerance
           && length(a.maximum - b.maximum) < tolerance;
}
} // namespace

auto tParseMsftLod = test("LevelOfDetail/readsMsftLodAndScreenCoverage") = []
{
    auto result = importLevelOfDetailDocument(
        "[1]", R"(,"extras":{"MSFT_screencoverage":[0.5,0.1]})");
    check(result.model.has_value());

    const auto& model = *result.model;
    check(model.warnings.empty());
    check(model.levelOfDetailChains.size() == 1);
    check(countSceneNodes(model) == 1);

    const auto* chain = findLevelOfDetailChain(model, 0);
    check(chain != nullptr);
    check(chain->levels.size() == 2);
    check(chain->levels[0].meshIndex == 0);
    check(chain->levels[1].nodeIndex == 1);
    check(chain->levels[1].meshIndex == 1);
    check(isNear(chain->levels[0].detailShare, 1.f));
    check(isNear(chain->levels[1].detailShare, 0.5f));
    check(isNear(chain->levels[0].screenCoverage, 0.5f));
    check(isNear(chain->levels[1].screenCoverage, 0.1f));
    check(findLevelOfDetailChain(model, 1) == nullptr);
};

auto tMismatchedCoverage = test("LevelOfDetail/ignoresMismatchedScreenCoverage") = []
{
    auto result = importLevelOfDetailDocument(
        "[1]", R"(,"extras":{"MSFT_screencoverage":[0.5]})");
    check(result.model.has_value());

    const auto& chain = result.model->levelOfDetailChains[0];
    check(chain.levels[0].screenCoverage == noScreenCoverage);
    check(result.model->warnings.size() == 1);
};

auto tInvalidLodNode = test("LevelOfDetail/rejectsInvalidLevelNodes") = []
{
    check(!importLevelOfDetailDocument("[7]", "").model.has_value());
    check(!importLevelOfDetailDocument("[0]", "").model.has_value());
    check(!importLevelOfDetailDocument("\"one\"", "").model.has_value());
};

auto tChooseByDetailShare = test("LevelOfDetail/choosesLevelByDetailShare") = []
{
    auto chain = makeChainWithShares();
    check(chooseLevelForDetailShare(chain, 1.f) == 0);
    check(chooseLevelForDetailShare(chain, 0.75f) == 0);
    check(chooseLevelForDetailShare(chain, 0.5f) == 1);
    check(chooseLevelForDetailShare(chain, 0.3f) == 1);
    check(chooseLevelForDetailShare(chain, 0.25f) == 2);
    check(chooseLevelForDetailShare(chain, 0.f) == 2);
    check(chooseLevelForDetailShare(chain, 2.f) == 0);
};

auto tChooseByCoverage = test("LevelOfDetail/choosesLevelByScreenCoverage") = []
{
    auto chain = makeChainWithShares();
    check(chooseLevelForScreenCoverage(chain, 0.001f) == 0);

    chain.levels[0].screenCoverage = 0.2f;
    chain.levels[1].screenCoverage = 0.05f;
    chain.levels[2].screenCoverage = 0.01f;
    check(chooseLevelForScreenCoverage(chain, 0.5f) == 0);
    check(chooseLevelForScreenCoverage(chain, 0.2f) == 0);
    check(chooseLevelForScreenCoverage(chain, 0.1f) == 1);
    check(chooseLevelForScreenCoverage(chain, 0.02f) == 2);
    check(chooseLevelForScreenCoverage(chain, 0.001f) == -1);
};

auto tEstimateCoverage = test("LevelOfDetail/estimatesScreenCoverage") = []
{
    auto bounds = Bounds {{-1, -1, -1}, {1, 1, 1}};
    auto fov = 1.f;
    check(estimateScreenCoverage(bounds, {0, 0, 0}, fov, 1.f) == 1.f);
    check(estimateScreenCoverage(Bounds {}, {0, 0, 10}, fov, 1.f) == 0.f);

    auto closeCoverage = estimateScreenCoverage(bounds, {0, 0, 5}, fov, 1.f);
    auto distantCoverage = estimateScreenCoverage(bounds, {0, 0, 50}, fov, 1.f);
    auto wideCoverage = estimateScreenCoverage(bounds, {0, 0, 50}, fov, 2.f);
    check(closeCoverage > distantCoverage);
    check(distantCoverage > 0.f);
    check(wideCoverage < distantCoverage);
};

auto tShowLevels = test("LevelOfDetail/showsLevelsForDetailShare") = []
{
    auto result = importLevelOfDetailDocument("[1]", "");
    check(result.model.has_value());

    auto& model = *result.model;
    check(chooseMeshForDetailShare(model, 0, 0.5f) == 1);
    check(chooseMeshForDetailShare(model, 1, 0.5f) == 1);

    showLevelsOfDetailForDetailShare(model, 0.5f);
    check(model.nodes[0].meshIndex == 1);

    showLevelsOfDetailForDetailShare(model, 1.f);
    check(model.nodes[0].meshIndex == 0);
};

auto tBlenderLevels = test("LevelOfDetail/blenderAuthoredAndGeneratedLevels") = []
{
    auto result =
        importGltf(FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / "LevelsOfDetail.glb");
    check(result.model.has_value());

    const auto& model = *result.model;
    check(model.warnings.empty());
    check(countSceneNodes(model) == 2);

    const auto* rock = findLevelOfDetailChain(model, findNode(model, "Rock"));
    check(rock != nullptr);
    check(rock->levels.size() == 2);
    check(rock->levels[1].nodeIndex == findNode(model, "Rock_LOD1"));
    check(rock->levels[1].detailShare < 0.5f);
    check(isNear(rock->levels[0].screenCoverage, 0.1f));
    check(isNear(rock->levels[1].screenCoverage, 0.01f));

    const auto* post = findLevelOfDetailChain(model, findNode(model, "Post"));
    check(post != nullptr);
    check(post->levels.size() == 3);
    check(isNear(post->levels[1].detailShare, 0.5f, 0.05f));
    check(isNear(post->levels[2].detailShare, 0.25f, 0.05f));
    check(post->levels[1].screenCoverage == noScreenCoverage);
};

auto tSimplifyPrimitive = test("LevelOfDetail/simplifiesKeepingBounds") = []
{
    auto sphere = makeSphereWithMorphTarget();
    auto originalTriangles = static_cast<int>(sphere.indices.size()) / 3;
    auto simplified = simplifyPrimitive(sphere, 0.25f);
    auto triangles = static_cast<int>(simplified.indices.size()) / 3;

    check(triangles > 0);
    check(triangles <= originalTriangles / 2);
    check(simplified.vertices.size() < sphere.vertices.size());
    check(simplified.morphTargets.size() == 1);
    check(simplified.morphTargets[0].positions.size() == simplified.vertices.size());
    check(boundsMatch(simplified.bounds, sphere.bounds, 0.1f));

    for (auto index: simplified.indices)
        check(index < static_cast<std::uint32_t>(simplified.vertices.size()));

    auto unchanged = simplifyPrimitive(sphere, 1.f);
    check(unchanged.indices.size() == sphere.indices.size());
};

auto tCoarserIndices = test("LevelOfDetail/coarserIndicesShareTheVertices") = []
{
    auto sphere = makeSphereWithMorphTarget();
    auto shares = Vector<float> {0.5f, 0.49f, 0.1f};
    auto levels = makeCoarserIndices(sphere, shares);
    check(levels.size() == 2, "a level hardly coarser than the last is left out");

    auto previousCount = sphere.indices.size();
    auto previousError = 0.f;

    for (const auto& level: levels)
    {
        check(level.indices.size() < previousCount && level.indices.size() >= 3);
        check(level.error >= previousError && level.error > 0.f);
        previousCount = level.indices.size();
        previousError = level.error;

        for (auto index: level.indices)
            check(index < static_cast<std::uint32_t>(sphere.vertices.size()));
    }

    check(previousError < 0.1f * length(sphere.bounds.size()));

    auto points = sphere;
    points.topology = Topology::Points;
    check(makeCoarserIndices(points, shares).empty());
};

auto tGenerateLevels = test("LevelOfDetail/generatesLevelsAtRuntime") = []
{
    auto model = makeSphereModel();
    auto shares = Array<float, 2> {0.5f, 0.25f};
    generateLevelsOfDetail(model, shares);

    check(model.levelOfDetailChains.size() == 1);
    check(countSceneNodes(model) == 1);

    const auto* chain = findLevelOfDetailChain(model, 0);
    check(chain != nullptr);
    check(chain->levels.size() == 3);
    check(chain->levels[1].detailShare < 1.f);
    check(chain->levels[2].detailShare < chain->levels[1].detailShare);
    check(model.nodes[chain->levels[2].nodeIndex].meshIndex
          == chain->levels[2].meshIndex);
    check(chooseMeshForDetailShare(model, 0, 0.2f) == chain->levels[2].meshIndex);

    generateLevelsOfDetail(model, shares);
    check(model.levelOfDetailChains.size() == 1);
};
