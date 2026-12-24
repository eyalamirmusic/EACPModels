#include "SurfaceMarkMesh.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
void SurfaceMarkMesh::addStrip(Span<const SurfaceMarkPoint> points)
{
    if (points.size() < 2)
        return;

    auto along = 0.f;
    auto last = points[0].position;

    for (const auto& point: points)
    {
        along += length(point.position - last);
        last = point.position;
        auto first = static_cast<std::uint32_t>(vertices.size());

        for (auto across: {-1.f, 1.f})
            vertices.add({.position = point.position - point.halfWidth * across,
                          .across = across,
                          .along = along,
                          .width = 2.f * length(point.halfWidth),
                          .strength = point.strength,
                          .seconds = point.seconds});

        if (&point != &points[0])
            for (auto index:
                 {first - 2, first - 1, first, first, first - 1, first + 1})
                indices.add(index);
    }
}

float surfaceMarkFade(const SurfaceMarkSettings& settings,
                      float birthSeconds,
                      float nowSeconds)
{
    auto age = nowSeconds - birthSeconds;

    if (settings.loopSeconds > 0.f)
        age -= std::floor(age / settings.loopSeconds) * settings.loopSeconds;

    if (age < 0.f)
        return 0.f;

    auto fading = std::max(settings.lifeSeconds - settings.holdSeconds, 1e-3f);
    auto share = std::clamp((age - settings.holdSeconds) / fading, 0.f, 1.f);
    return 1.f - share * share * (3.f - 2.f * share);
}
} // namespace EACPModels::Blocks
