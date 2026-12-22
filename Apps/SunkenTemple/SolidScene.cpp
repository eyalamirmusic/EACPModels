#include "SolidScene.h"

#include <EACPModels/Extraction/MeshExtraction.h>

#include <algorithm>
#include <cmath>

namespace SunkenTempleDemo
{
namespace
{
constexpr auto trianglesPerCluster = 48;

float dotOf(const Vec3& a, const Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

bool reaches(const Ray& ray, const Bounds& bounds, float maxDistance)
{
    auto entry = 0.f;
    auto exit = maxDistance;

    auto clipTo = [&](float origin, float direction, float low, float high)
    {
        if (std::abs(direction) < 1e-8f)
            return origin >= low && origin <= high;

        auto toLow = (low - origin) / direction;
        auto toHigh = (high - origin) / direction;
        entry = std::max(entry, std::min(toLow, toHigh));
        exit = std::min(exit, std::max(toLow, toHigh));
        return entry <= exit;
    };

    const auto& low = bounds.minimum;
    const auto& high = bounds.maximum;
    return clipTo(ray.origin.x, ray.direction.x, low.x, high.x)
           && clipTo(ray.origin.y, ray.direction.y, low.y, high.y)
           && clipTo(ray.origin.z, ray.direction.z, low.z, high.z);
}
} // namespace

SolidScene::SolidScene(const Model& model)
{
    auto options = MeshExtractionOptions {};
    options.attributes.normals = false;
    options.grouping = MeshGrouping::OnePerPrimitive;

    for (const auto& mesh: extractMeshes(model, options))
    {
        for (int i = 0; i < mesh.getNumTriangles(); ++i)
        {
            if (i % trianglesPerCluster == 0)
                clusters.add({.bounds = {}, .first = triangles.size(), .count = 0});

            auto cornerAt = [&](int corner)
            {
                return mesh
                    .positions[static_cast<int>(mesh.indices[3 * i + corner])];
            };

            auto a = cornerAt(0);
            auto b = cornerAt(1);
            auto c = cornerAt(2);
            triangles.add({a, b - a, c - a});

            auto& cluster = clusters.back();
            cluster.bounds.include(a);
            cluster.bounds.include(b);
            cluster.bounds.include(c);
            ++cluster.count;
        }
    }
}

std::optional<float> SolidScene::hit(const Ray& ray, const Triangle& triangle)
{
    auto p = cross(ray.direction, triangle.edgeB);
    auto determinant = dotOf(triangle.edgeA, p);

    if (std::abs(determinant) < 1e-12f)
        return {};

    auto inverse = 1.f / determinant;
    auto fromCorner = ray.origin - triangle.corner;
    auto u = dotOf(fromCorner, p) * inverse;

    if (u < 0.f || u > 1.f)
        return {};

    auto q = cross(fromCorner, triangle.edgeA);
    auto v = dotOf(ray.direction, q) * inverse;

    if (v < 0.f || u + v > 1.f)
        return {};

    auto distance = dotOf(triangle.edgeB, q) * inverse;
    return distance > 0.f ? std::optional {distance} : std::nullopt;
}

std::optional<float> SolidScene::firstHit(const Ray& ray, float maxDistance) const
{
    auto nearest = maxDistance;
    auto found = false;

    for (const auto& cluster: clusters)
    {
        if (!reaches(ray, cluster.bounds, nearest))
            continue;

        for (int i = cluster.first; i < cluster.first + cluster.count; ++i)
        {
            auto distance = hit(ray, triangles[i]);

            if (distance && *distance < nearest)
            {
                nearest = *distance;
                found = true;
            }
        }
    }

    return found ? std::optional {nearest} : std::nullopt;
}
} // namespace SunkenTempleDemo
