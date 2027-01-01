#include "EyeTilt.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Render
{
namespace
{
constexpr auto irisCentreTolerance = 1e-3f;

bool isAtIrisCentre(const Vertex& vertex)
{
    return std::abs(vertex.uv0.x - 0.5f) < irisCentreTolerance
           && std::abs(vertex.uv0.y - 0.5f) < irisCentreTolerance;
}

const Vertex& nearestTo(const Vec3& position, const Vector<const Vertex*>& centres)
{
    auto distance = [&](const Vertex* centre)
    { return length(centre->position - position); };

    return **std::min_element(centres.begin(),
                              centres.end(),
                              [&](const Vertex* a, const Vertex* b)
                              { return distance(a) < distance(b); });
}

float sineBetween(const Vec3& normal, const Vec3& axis)
{
    auto cosine = dot(normal, axis);
    return cosine > 0.f ? std::sqrt(std::max(1.f - cosine * cosine, 0.f)) : 1.f;
}
} // namespace

Vector<float> eyeTilts(const Primitive& primitive)
{
    auto centres = Vector<const Vertex*> {};

    for (const auto& vertex: primitive.vertices)
        if (isAtIrisCentre(vertex))
            centres.add(&vertex);

    auto tilts = Vector<float>(primitive.vertices.size());

    if (centres.empty())
        return tilts;

    for (int i = 0; i < tilts.size(); ++i)
    {
        const auto& vertex = primitive.vertices[i];
        tilts[i] =
            sineBetween(normalize(vertex.normal),
                        normalize(nearestTo(vertex.position, centres).normal));
    }

    return tilts;
}
} // namespace EACPModels::Render
