#include "AreaLights.h"

#include "../Scene/PunctualLights.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
Vec4 inverseAt(int column, int row)
{
    const auto* texel =
        ltcInverseMatrices.data() + (row * ltcTableSize + column) * 4;
    return {texel[0], texel[1], texel[2], texel[3]};
}

Vec2 magnitudeAt(int column, int row)
{
    const auto* texel = ltcMagnitudes.data() + (row * ltcTableSize + column) * 2;
    return {texel[0], texel[1]};
}

template <typename T>
T bilerp(const T& a, const T& b, const T& c, const T& d, float x, float y)
{
    return lerp(lerp(a, b, x), lerp(c, d, x), y);
}

Vec3 edgeVectorFormFactor(const Vec3& from, const Vec3& to)
{
    auto x = dot(from, to);
    auto y = std::abs(x);
    auto a = 0.8543985f + (0.4965155f + 0.0145206f * y) * y;
    auto b = 3.4175940f + (4.1616724f + y) * y;
    auto v = a / b;
    auto thetaOverSinTheta =
        x > 0.f ? v : 0.5f / std::sqrt(std::max(1.f - x * x, 1e-7f)) - v;
    return cross(from, to) * thetaOverSinTheta;
}

float clippedSphereFormFactor(const Vec3& f)
{
    auto l = length(f);
    return std::max((l * l + f.z) / (l + 1.f), 0.f);
}
} // namespace

LtcFit ltcFitAt(float roughness, float nDotV)
{
    auto last = static_cast<float>(ltcTableSize - 1);
    auto u = std::clamp(roughness, 0.f, 1.f) * last;
    auto v = std::sqrt(std::clamp(1.f - nDotV, 0.f, 1.f)) * last;
    auto column = std::min(static_cast<int>(u), ltcTableSize - 2);
    auto row = std::min(static_cast<int>(v), ltcTableSize - 2);
    auto x = u - static_cast<float>(column);
    auto y = v - static_cast<float>(row);

    auto fit = LtcFit {};
    fit.inverse = bilerp(inverseAt(column, row),
                         inverseAt(column + 1, row),
                         inverseAt(column, row + 1),
                         inverseAt(column + 1, row + 1),
                         x,
                         y);
    fit.magnitude = bilerp(magnitudeAt(column, row),
                           magnitudeAt(column + 1, row),
                           magnitudeAt(column, row + 1),
                           magnitudeAt(column + 1, row + 1),
                           x,
                           y);
    return fit;
}

Array<Vec3, 4> rectLightCorners(const PunctualLight& light)
{
    const auto& centre = light.position;
    const auto& w = light.halfWidth;
    const auto& h = light.halfHeight;
    return {centre - w - h, centre - w + h, centre + w + h, centre + w - h};
}

float ltcPolygonIntegral(const Vec3& normal,
                         const Vec3& view,
                         const Vec3& position,
                         const Array<Vec3, 4>& corners,
                         const Vec4& inverse)
{
    auto lightNormal = cross(corners[1] - corners[0], corners[3] - corners[0]);
    if (dot(lightNormal, position - corners[0]) < 0.f)
        return 0.f;

    auto tangent = view - normal * dot(view, normal);
    tangent = length(tangent) > 1e-6f ? normalize(tangent)
                                      : normalize(cross(normal, Vec3 {0, 0, 1}));
    // Left-handed, as the fit's frame is: the corners' winding flips with it.
    auto bitangent = cross(tangent, normal);

    auto local = Array<Vec3, 4> {};

    for (int i = 0; i < 4; ++i)
    {
        auto d = corners[i] - position;
        auto frame = Vec3 {dot(tangent, d), dot(bitangent, d), dot(normal, d)};
        auto transformed = Vec3 {inverse.x * frame.x + inverse.z * frame.z,
                                 frame.y,
                                 inverse.y * frame.x + inverse.w * frame.z};
        local[i] = normalize(transformed);
    }

    auto sum = Vec3 {};

    for (int i = 0; i < 4; ++i)
        sum = sum + edgeVectorFormFactor(local[i], local[(i + 1) % 4]);

    return clippedSphereFormFactor(sum);
}
} // namespace EACPModels
