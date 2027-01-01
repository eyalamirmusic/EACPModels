#include "MeshProcessing.h"
#include "../Import/Tangents.h"
#include "CornerAttributes.h"

#include <eacp/Core/Maths/Constants.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace EACPModels
{
namespace
{
template <typename V>
bool areWithin(const V& a, const V& b, float tolerance)
{
    return length(a - b) <= tolerance;
}

bool haveTheSameJoints(const Vertex& a, const Vertex& b)
{
    for (int i = 0; i < 4; ++i)
        if (a.joints[i] != b.joints[i])
            return false;
    return true;
}

bool haveMatchingMorphDeltas(const Primitive& p,
                             int a,
                             int b,
                             const WeldTolerances& tolerances)
{
    for (const auto& target: p.morphTargets)
    {
        if (!target.positions.empty()
            && !areWithin(
                target.positions[a], target.positions[b], tolerances.position))
            return false;
        if (!target.normals.empty()
            && !areWithin(target.normals[a], target.normals[b], tolerances.normal))
            return false;
        if (!target.tangents.empty()
            && !areWithin(
                target.tangents[a], target.tangents[b], tolerances.tangent))
            return false;
    }
    return true;
}

bool areWeldable(const Primitive& p, int a, int b, const WeldTolerances& tolerances)
{
    const auto& first = p.vertices[a];
    const auto& second = p.vertices[b];
    auto sameHandedness = (first.tangent.w < 0) == (second.tangent.w < 0);

    return areWithin(first.position, second.position, tolerances.position)
           && areWithin(first.normal, second.normal, tolerances.normal)
           && areWithin(
               first.tangent.xyz(), second.tangent.xyz(), tolerances.tangent)
           && sameHandedness
           && areWithin(first.uv0, second.uv0, tolerances.textureCoordinate)
           && areWithin(first.uv1, second.uv1, tolerances.textureCoordinate)
           && areWithin(first.colour, second.colour, tolerances.colour)
           && haveTheSameJoints(first, second)
           && areWithin(first.weights, second.weights, tolerances.skinWeight)
           && haveMatchingMorphDeltas(p, a, b, tolerances);
}

struct GridCell
{
    std::int64_t x = 0, y = 0, z = 0;

    bool operator==(const GridCell&) const = default;
};

struct GridCellHash
{
    std::size_t operator()(const GridCell& cell) const
    {
        auto hash = std::hash<std::int64_t> {};
        auto combined = hash(cell.x);
        combined = combined * 1000003u ^ hash(cell.y);
        return combined * 1000003u ^ hash(cell.z);
    }
};

// Vertices hashed into cells as wide as the position tolerance, so every
// vertex within the tolerance of another lies in one of the 27 cells around it.
class VertexPositionGrid
{
public:
    explicit VertexPositionGrid(float positionTolerance)
        : cellSize(std::max(positionTolerance, 1e-7f))
    {
    }

    GridCell cellAt(const Vec3& position) const
    {
        return {static_cast<std::int64_t>(std::floor(position.x / cellSize)),
                static_cast<std::int64_t>(std::floor(position.y / cellSize)),
                static_cast<std::int64_t>(std::floor(position.z / cellSize))};
    }

    template <typename Matches>
    int findMatch(const Vec3& position, Matches matches) const
    {
        auto centre = cellAt(position);
        for (auto dx = -1; dx <= 1; ++dx)
            for (auto dy = -1; dy <= 1; ++dy)
                for (auto dz = -1; dz <= 1; ++dz)
                {
                    auto found =
                        cells.find({centre.x + dx, centre.y + dy, centre.z + dz});
                    if (found == cells.end())
                        continue;
                    for (auto candidate: found->second)
                        if (matches(candidate))
                            return candidate;
                }
        return -1;
    }

    void add(const Vec3& position, int vertex)
    {
        cells[cellAt(position)].add(vertex);
    }

private:
    float cellSize;
    std::unordered_map<GridCell, Vector<int>, GridCellHash> cells;
};

// For each vertex, the first earlier vertex it matches, or itself.
template <typename Matches>
Vector<int> findFirstMatchingVertices(const Primitive& p,
                                      float positionTolerance,
                                      Matches matches)
{
    auto grid = VertexPositionGrid {positionTolerance};
    auto firstMatch = Vector<int> {};
    firstMatch.resize(p.vertices.size(), -1);

    for (int i = 0; i < p.vertices.size(); ++i)
    {
        const auto& position = p.vertices[i].position;
        auto match = grid.findMatch(
            position, [&](int earlier) { return matches(earlier, i); });

        if (match >= 0)
        {
            firstMatch[i] = match;
            continue;
        }

        firstMatch[i] = i;
        grid.add(position, i);
    }
    return firstMatch;
}

void keepOnlyFirstVertices(Primitive& p, const Vector<int>& firstMatch)
{
    auto remap = Vector<std::uint32_t> {};
    remap.resize(p.vertices.size(), 0);
    auto kept = Vector<Vertex> {};
    auto keptTargets = Vector<MorphTarget> {};
    keptTargets.resize(p.morphTargets.size());

    for (int i = 0; i < p.vertices.size(); ++i)
    {
        if (firstMatch[i] != i)
        {
            remap[i] = remap[firstMatch[i]];
            continue;
        }

        remap[i] = static_cast<std::uint32_t>(kept.size());
        kept.add(p.vertices[i]);

        for (int t = 0; t < p.morphTargets.size(); ++t)
        {
            const auto& source = p.morphTargets[t];
            auto& target = keptTargets[t];
            if (!source.positions.empty())
                target.positions.add(source.positions[i]);
            if (!source.normals.empty())
                target.normals.add(source.normals[i]);
            if (!source.tangents.empty())
                target.tangents.add(source.tangents[i]);
        }
    }

    for (auto& index: p.indices)
        index = remap[index];

    p.vertices = std::move(kept);
    p.morphTargets = std::move(keptTargets);
}

float cornerAngle(const Vec3& corner, const Vec3& next, const Vec3& previous)
{
    auto along = next - corner;
    auto across = previous - corner;
    return std::atan2(length(cross(along, across)), dot(along, across));
}

// The corners of group g are corners[offsets[g]] up to corners[offsets[g + 1]],
// where g is a vertex's groupOfVertex.
struct CornersAtPosition
{
    Vector<int> groupOfVertex;
    Vector<int> offsets;
    Vector<int> corners;
};

// Every triangle corner, grouped by the position its vertex lies at, so the
// corners of split vertices (a seam, a sharp edge) share a group.
CornersAtPosition groupCornersByPosition(const Primitive& p)
{
    auto tolerance = WeldTolerances {}.position;
    auto samePosition = [&](int a, int b)
    { return areWithin(p.vertices[a].position, p.vertices[b].position, tolerance); };
    auto grouped = CornersAtPosition {};
    grouped.groupOfVertex = findFirstMatchingVertices(p, tolerance, samePosition);
    const auto& group = grouped.groupOfVertex;

    grouped.offsets.resize(p.vertices.size() + 1, 0);
    for (auto index: p.indices)
        ++grouped.offsets[group[index] + 1];
    for (int i = 0; i < p.vertices.size(); ++i)
        grouped.offsets[i + 1] += grouped.offsets[i];

    auto filled = grouped.offsets;
    grouped.corners.resize(p.indices.size(), 0);
    for (int corner = 0; corner < p.indices.size(); ++corner)
        grouped.corners[filled[group[p.indices[corner]]]++] = corner;

    return grouped;
}

Vector<float> findCornerAngles(const Primitive& p)
{
    auto angles = Vector<float> {};
    angles.resize(p.indices.size(), 0.f);
    for (int corner = 0; corner < p.indices.size(); ++corner)
    {
        auto first = corner - corner % 3;
        auto at = [&](int offset)
        {
            return p.vertices[p.indices[first + (corner - first + offset) % 3]]
                .position;
        };
        angles[corner] = cornerAngle(at(0), at(1), at(2));
    }
    return angles;
}

bool isTriangleList(const Primitive& p)
{
    return p.topology == Topology::Triangles && !p.indices.empty()
           && p.indices.size() % 3 == 0;
}

bool hasTangents(const Primitive& p)
{
    for (const auto& vertex: p.vertices)
        if (vertex.tangent != Vec4 {})
            return true;
    return false;
}

int normalMapTextureCoordinateSet(const Model& model, const Primitive& p)
{
    if (p.materialIndex < 0 || p.materialIndex >= model.materials.size())
        return 0;
    auto set = tangentMapSlot(model.materials[p.materialIndex]).texCoord;
    return set == 1 ? 1 : 0;
}

void regenerateTangents(Model& model, Primitive& p)
{
    auto tangents =
        Detail::Tangents {p, normalMapTextureCoordinateSet(model, p), {}};
    if (!tangents.generate())
    {
        model.warnings.add("MikkTSpace could not regenerate tangents");
        return;
    }
    Detail::assignCorners(p, &Vertex::tangent, tangents.corners);
}
} // namespace

void weldMatchingVertices(Primitive& primitive, const WeldTolerances& tolerances)
{
    auto matches = [&](int a, int b)
    { return areWeldable(primitive, a, b, tolerances); };
    keepOnlyFirstVertices(
        primitive,
        findFirstMatchingVertices(primitive, tolerances.position, matches));
}

void replaceNormalsWithFaceNormals(Primitive& primitive)
{
    if (isTriangleList(primitive))
        Detail::assignFlatNormals(primitive);
}

void replaceNormalsWithSmoothNormalsByAngle(Primitive& primitive,
                                            float smoothingAngleDegrees)
{
    if (!isTriangleList(primitive))
        return;

    auto& p = primitive;
    auto faceNormals = Vector<Vec3> {};
    for (int first = 0; first < p.indices.size(); first += 3)
        faceNormals.add(Detail::triangleNormal(p, first));

    auto angles = findCornerAngles(p);
    auto grouped = groupCornersByPosition(p);
    auto smallestCosine =
        std::cos(eacp::Maths::radians(smoothingAngleDegrees)) - 1e-6f;

    auto corners = Vector<Vec3> {};
    corners.resize(p.indices.size());

    for (int corner = 0; corner < p.indices.size(); ++corner)
    {
        auto vertex = p.indices[corner];
        auto group = grouped.groupOfVertex[vertex];
        const auto& ownFace = faceNormals[corner / 3];
        auto sum = Vec3 {};

        for (auto at = grouped.offsets[group]; at < grouped.offsets[group + 1]; ++at)
        {
            auto other = grouped.corners[at];
            const auto& otherFace = faceNormals[other / 3];
            if (dot(ownFace, otherFace) >= smallestCosine)
                sum += otherFace * angles[other];
        }

        auto smooth = Detail::unitLengthOrZero(sum);
        corners[corner] = smooth != Vec3 {}    ? smooth
                          : ownFace != Vec3 {} ? ownFace
                                               : p.vertices[vertex].normal;
    }

    Detail::assignCorners(p, &Vertex::normal, corners);
}

void processMeshes(Model& model, const MeshProcessing& processing)
{
    for (auto& mesh: model.meshes)
        for (auto& primitive: mesh.primitives)
        {
            if (processing.normals != NormalShading::AsAuthored
                && isTriangleList(primitive))
            {
                auto hadTangents = hasTangents(primitive);

                if (processing.normals == NormalShading::Flat)
                    replaceNormalsWithFaceNormals(primitive);
                else
                    replaceNormalsWithSmoothNormalsByAngle(
                        primitive, processing.smoothingAngleDegrees);

                if (hadTangents)
                    regenerateTangents(model, primitive);
            }

            if (processing.weldVertices)
                weldMatchingVertices(primitive, processing.weldTolerances);
        }
}
} // namespace EACPModels
