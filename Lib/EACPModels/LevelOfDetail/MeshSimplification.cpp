#include "MeshSimplification.h"
#include "../Scene/SceneTraversal.h"
#include "LevelsOfDetail.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace EACPModels
{
namespace
{
constexpr auto attributesPerVertex = 9;
constexpr auto unusedVertex = ~std::uint32_t {};

Vector<std::uint32_t> getTriangleIndices(const Primitive& primitive)
{
    if (!primitive.indices.empty())
        return primitive.indices;

    auto indices = Vector<std::uint32_t> {};
    indices.reserve(primitive.vertices.size());

    for (int i = 0; i < primitive.vertices.size(); ++i)
        indices.add(static_cast<std::uint32_t>(i));

    return indices;
}

Vector<float> getPositions(const Primitive& primitive)
{
    auto positions = Vector<float> {};
    positions.reserve(primitive.vertices.size() * 3);

    for (const auto& vertex: primitive.vertices)
    {
        positions.add(vertex.position.x);
        positions.add(vertex.position.y);
        positions.add(vertex.position.z);
    }

    return positions;
}

Vector<float> getSimplificationAttributes(const Primitive& primitive)
{
    auto attributes = Vector<float> {};
    attributes.reserve(primitive.vertices.size() * attributesPerVertex);

    for (const auto& vertex: primitive.vertices)
    {
        for (auto value: {vertex.normal.x,
                          vertex.normal.y,
                          vertex.normal.z,
                          vertex.uv0.x,
                          vertex.uv0.y,
                          vertex.colour.x,
                          vertex.colour.y,
                          vertex.colour.z,
                          vertex.colour.w})
            attributes.add(value);
    }

    return attributes;
}

Array<float, attributesPerVertex>
    getAttributeWeights(const SimplificationSettings& settings)
{
    auto normal = settings.normalWeight;
    auto uv = settings.textureCoordinateWeight;
    auto colour = settings.colourWeight;
    return {normal, normal, normal, uv, uv, colour, colour, colour, colour};
}

template <typename T>
Vector<T> keepUsedVertices(const Vector<T>& values,
                           const Vector<std::uint32_t>& keptVertices)
{
    auto kept = Vector<T> {};

    if (values.empty())
        return kept;

    kept.reserve(keptVertices.size());

    for (auto vertex: keptVertices)
        kept.add(values[static_cast<int>(vertex)]);

    return kept;
}

void dropUnusedVertices(const Primitive& source, Primitive& simplified)
{
    auto remap = Vector<std::uint32_t> {};
    remap.resize(source.vertices.size(), unusedVertex);
    auto keptVertices = Vector<std::uint32_t> {};

    for (auto& index: simplified.indices)
    {
        auto& newIndex = remap[static_cast<int>(index)];

        if (newIndex == unusedVertex)
        {
            newIndex = static_cast<std::uint32_t>(keptVertices.size());
            keptVertices.add(index);
        }

        index = newIndex;
    }

    simplified.vertices = keepUsedVertices(source.vertices, keptVertices);
    simplified.morphTargets.clear();

    for (const auto& target: source.morphTargets)
    {
        auto& kept = simplified.morphTargets.emplace_back();
        kept.positions = keepUsedVertices(target.positions, keptVertices);
        kept.normals = keepUsedVertices(target.normals, keptVertices);
        kept.tangents = keepUsedVertices(target.tangents, keptVertices);
    }
}

Bounds measureBounds(const Primitive& primitive)
{
    auto bounds = Bounds {};

    for (const auto& vertex: primitive.vertices)
        bounds.include(vertex.position);

    return bounds;
}

Vector<std::uint32_t> simplifyIndices(const Primitive& primitive,
                                      const Vector<std::uint32_t>& indices,
                                      float detailShare,
                                      const SimplificationSettings& settings,
                                      float* relativeError = nullptr)
{
    auto triangles = indices.size() / 3;
    auto targetTriangles = std::max(
        1,
        static_cast<int>(std::lround(static_cast<float>(triangles) * detailShare)));
    auto targetIndexCount = static_cast<std::size_t>(targetTriangles) * 3;

    auto positions = getPositions(primitive);
    auto attributes = getSimplificationAttributes(primitive);
    auto weights = getAttributeWeights(settings);
    auto options = settings.lockBorder ? unsigned {meshopt_SimplifyLockBorder} : 0u;

    auto simplified = Vector<std::uint32_t> {};
    simplified.resize(indices.getSize());

    auto indexCount =
        meshopt_simplifyWithAttributes(simplified.data(),
                                       indices.data(),
                                       indices.getSize(),
                                       positions.data(),
                                       primitive.vertices.getSize(),
                                       sizeof(float) * 3,
                                       attributes.data(),
                                       sizeof(float) * attributesPerVertex,
                                       weights.data(),
                                       attributesPerVertex,
                                       nullptr,
                                       targetIndexCount,
                                       settings.maximumError,
                                       options,
                                       relativeError);
    simplified.resize(indexCount);
    return simplified;
}

bool canSimplify(const Primitive& primitive, const Vector<std::uint32_t>& indices)
{
    if (primitive.topology != Topology::Triangles || indices.size() < 6)
        return false;

    auto vertexCount = static_cast<std::uint32_t>(primitive.vertices.size());
    return std::all_of(indices.begin(),
                       indices.end(),
                       [&](std::uint32_t index) { return index < vertexCount; });
}

bool isSceneNodeWithMesh(const Model& model, int nodeIndex)
{
    auto meshIndex = model.nodes[nodeIndex].meshIndex;
    return meshIndex >= 0 && meshIndex < model.meshes.size();
}

Vector<int> findSceneNodesToSimplify(const Model& model)
{
    auto nodes = Vector<int> {};

    visitSceneNodes(model,
                    [&](int nodeIndex, const Mat4&)
                    {
                        if (isSceneNodeWithMesh(model, nodeIndex)
                            && !findLevelOfDetailChain(model, nodeIndex))
                            nodes.add(nodeIndex);
                    });

    return nodes;
}

Vector<int> addSimplifiedMeshes(Model& model,
                                int meshIndex,
                                Span<const float> detailShares,
                                const SimplificationSettings& settings)
{
    auto meshIndices = Vector<int> {};
    auto previousTriangles = countTriangles(model.meshes[meshIndex]);

    for (auto share: detailShares)
    {
        auto simplified = simplifyMesh(model.meshes[meshIndex], share, settings);
        auto triangles = countTriangles(simplified);

        if (triangles >= previousTriangles)
            continue;

        previousTriangles = triangles;
        simplified.name = model.meshes[meshIndex].name + "_LOD"
                          + std::to_string(meshIndices.size() + 1);
        meshIndices.add(model.meshes.size());
        model.meshes.add(std::move(simplified));
    }

    return meshIndices;
}

int addLevelNode(Model& model, int sceneNodeIndex, int meshIndex)
{
    const auto& sceneNode = model.nodes[sceneNodeIndex];
    auto node = Node {};
    node.name = model.meshes[meshIndex].name;
    node.local = sceneNode.local;
    node.meshIndex = meshIndex;
    node.skinIndex = sceneNode.skinIndex;
    node.weights = sceneNode.weights;
    model.nodes.add(std::move(node));
    return model.nodes.size() - 1;
}
} // namespace

Primitive simplifyPrimitive(const Primitive& primitive,
                            float detailShare,
                            const SimplificationSettings& settings)
{
    auto indices = getTriangleIndices(primitive);
    auto share = std::clamp(detailShare, 0.f, 1.f);

    if (share >= 1.f || !canSimplify(primitive, indices))
        return primitive;

    auto simplified = Primitive {};
    simplified.topology = primitive.topology;
    simplified.materialIndex = primitive.materialIndex;
    simplified.indices = simplifyIndices(primitive, indices, share, settings);
    dropUnusedVertices(primitive, simplified);
    simplified.bounds = measureBounds(simplified);
    return simplified;
}

Vector<CoarserIndices> makeCoarserIndices(const Primitive& primitive,
                                          Span<const float> detailShares,
                                          const SimplificationSettings& settings)
{
    constexpr auto worthwhileShare = 0.8f;
    auto levels = Vector<CoarserIndices> {};
    auto indices = getTriangleIndices(primitive);

    if (!canSimplify(primitive, indices))
        return levels;

    auto positions = getPositions(primitive);
    auto extent = meshopt_simplifyScale(
        positions.data(), primitive.vertices.getSize(), sizeof(float) * 3);
    auto previousCount = static_cast<float>(indices.size());

    for (auto share: detailShares)
    {
        auto level = CoarserIndices {};
        level.indices = simplifyIndices(
            primitive, indices, std::clamp(share, 0.f, 1.f), settings, &level.error);
        level.error *= extent;
        auto count = static_cast<float>(level.indices.size());

        if (level.indices.empty() || count > previousCount * worthwhileShare)
            continue;

        previousCount = count;
        levels.add(std::move(level));
    }

    return levels;
}

Mesh simplifyMesh(const Mesh& mesh,
                  float detailShare,
                  const SimplificationSettings& settings)
{
    auto simplified = Mesh {};
    simplified.name = mesh.name;
    simplified.weights = mesh.weights;

    for (const auto& primitive: mesh.primitives)
    {
        auto& added = simplified.primitives.emplace_back(
            simplifyPrimitive(primitive, detailShare, settings));
        simplified.bounds.include(added.bounds);
    }

    return simplified;
}

void generateLevelsOfDetail(Model& model,
                            Span<const float> detailShares,
                            const SimplificationSettings& settings)
{
    auto simplifiedMeshes = std::map<int, Vector<int>> {};

    for (auto nodeIndex: findSceneNodesToSimplify(model))
    {
        auto meshIndex = model.nodes[nodeIndex].meshIndex;
        auto found = simplifiedMeshes.find(meshIndex);

        if (found == simplifiedMeshes.end())
            found = simplifiedMeshes
                        .emplace(meshIndex,
                                 addSimplifiedMeshes(
                                     model, meshIndex, detailShares, settings))
                        .first;

        if (found->second.empty())
            continue;

        auto chain = LevelOfDetailChain {};
        chain.nodeIndex = nodeIndex;
        chain.levels.add(DetailLevel {nodeIndex, meshIndex});

        for (auto levelMesh: found->second)
            chain.levels.add(
                DetailLevel {addLevelNode(model, nodeIndex, levelMesh), levelMesh});

        model.levelOfDetailChains.add(std::move(chain));
    }

    measureDetailShares(model);
}
} // namespace EACPModels
