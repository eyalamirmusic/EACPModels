#include "VertexCurvature.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <tuple>

namespace EACPModels
{
namespace
{
struct SurfaceEdge
{
    int first = 0;
    int second = 0;
    float length = 0.f;
};

// Each vertex's point on the surface, which those split at a seam share.
struct SurfacePoints
{
    Vector<int> ofVertex;
    Vector<Vec3> positions;
    Vector<Vec3> normals;
};

SurfacePoints surfacePointsOf(const Primitive& primitive)
{
    const auto& vertices = primitive.vertices;
    auto placeOf = [&](int index)
    {
        const auto& p = vertices[index].position;
        return std::tuple {p.x, p.y, p.z};
    };

    auto order = Vector<int>(vertices.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(),
              order.end(),
              [&](int a, int b) { return placeOf(a) < placeOf(b); });

    auto points = SurfacePoints {};
    points.ofVertex = Vector<int>(vertices.size());

    for (int i = 0; i < order.size(); ++i)
    {
        const auto& vertex = vertices[order[i]];

        if (i == 0 || placeOf(order[i]) != placeOf(order[i - 1]))
        {
            points.positions.add(vertex.position);
            points.normals.add(Vec3 {});
        }

        auto point = points.positions.size() - 1;
        points.ofVertex[order[i]] = point;
        points.normals[point] = points.normals[point] + vertex.normal;
    }

    for (auto& normal: points.normals)
    {
        auto length = std::sqrt(dot(normal, normal));
        normal = length > 0.f ? normal / length : Vec3 {};
    }

    return points;
}

Vector<SurfaceEdge> surfaceEdgesOf(const Primitive& primitive,
                                   const SurfacePoints& points)
{
    auto indexed = !primitive.indices.empty();
    auto count = indexed ? primitive.indices.size() : primitive.vertices.size();
    auto pointAt = [&](int corner)
    {
        auto vertex = indexed ? static_cast<int>(primitive.indices[corner]) : corner;
        return points.ofVertex[vertex];
    };

    auto edges = Vector<SurfaceEdge> {};
    edges.reserve(count);

    for (int corner = 0; corner + 2 < count; corner += 3)
        for (int side = 0; side < 3; ++side)
        {
            auto edge = SurfaceEdge {pointAt(corner + side),
                                     pointAt(corner + (side + 1) % 3)};
            auto along =
                points.positions[edge.second] - points.positions[edge.first];
            edge.length = std::sqrt(dot(along, along));

            if (edge.length > 0.f)
                edges.add(edge);
        }

    return edges;
}

// At each point, the mean of what its edges hold: valueOf(edge, the far end).
// An edge counts by its length, so that rounding in a tiny one hardly does.
template <typename ValueOf>
Vector<float> averagedOverEdges(const Vector<SurfaceEdge>& edges,
                                int pointCount,
                                ValueOf&& valueOf)
{
    auto sums = Vector<float>(pointCount);
    auto lengths = Vector<float>(pointCount);

    for (const auto& edge: edges)
    {
        sums[edge.first] += valueOf(edge, edge.second) * edge.length;
        sums[edge.second] += valueOf(edge, edge.first) * edge.length;
        lengths[edge.first] += edge.length;
        lengths[edge.second] += edge.length;
    }

    for (int point = 0; point < pointCount; ++point)
        if (lengths[point] > 0.f)
            sums[point] /= lengths[point];

    return sums;
}
} // namespace

Vector<float> vertexCurvatures(const Primitive& primitive, int smoothingPasses)
{
    auto result = Vector<float>(primitive.vertices.size());

    if (primitive.topology != Topology::Triangles)
        return result;

    auto points = surfacePointsOf(primitive);
    auto edges = surfaceEdgesOf(primitive, points);
    auto pointCount = points.positions.size();

    auto turnAlong = [&](const SurfaceEdge& edge, int)
    {
        auto along = points.positions[edge.second] - points.positions[edge.first];
        auto turn = points.normals[edge.second] - points.normals[edge.first];
        return dot(turn, along) / (edge.length * edge.length);
    };
    auto curvatures = averagedOverEdges(edges, pointCount, turnAlong);

    for (int pass = 0; pass < smoothingPasses; ++pass)
    {
        auto around = averagedOverEdges(edges,
                                        pointCount,
                                        [&](const SurfaceEdge&, int farEnd)
                                        { return curvatures[farEnd]; });

        for (int point = 0; point < pointCount; ++point)
            curvatures[point] = (curvatures[point] + around[point]) * 0.5f;
    }

    for (int vertex = 0; vertex < result.size(); ++vertex)
        result[vertex] = curvatures[points.ofVertex[vertex]];

    return result;
}
} // namespace EACPModels
