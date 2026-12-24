#include "ShadowMaths.h"

#include "../Lighting/Directions.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels
{
namespace
{
constexpr auto halfPi = std::numbers::pi_v<float> * 0.5f;

Vec3 upFor(const Vec3& direction)
{
    return std::abs(direction.y) > 0.99f ? Vec3 {0.f, 0.f, 1.f}
                                         : Vec3 {0.f, 1.f, 0.f};
}

Vec3 boundsCorner(const Bounds& bounds, int corner)
{
    return {corner & 1 ? bounds.maximum.x : bounds.minimum.x,
            corner & 2 ? bounds.maximum.y : bounds.minimum.y,
            corner & 4 ? bounds.maximum.z : bounds.minimum.z};
}

float snapped(float value, float step)
{
    return std::floor(value / step) * step;
}

ShadowCascade fitCascade(const CascadeSliceSphere& sphere,
                         const Mat4& lightView,
                         const Bounds& sceneBounds,
                         int mapSize,
                         float farDistance,
                         float padding)
{
    auto radius = std::max(sphere.radius * (1.f + padding), 1e-4f);
    auto texel = 2.f * radius / static_cast<float>(std::max(mapSize, 1));
    auto centre = transformPoint(lightView, sphere.centre);
    auto x = snapped(centre.x, texel);
    auto y = snapped(centre.y, texel);

    auto nearest = centre.z + radius;
    auto farthest = centre.z - radius;

    if (!sceneBounds.empty())
        for (int corner = 0; corner < 8; ++corner)
            nearest = std::max(
                nearest,
                transformPoint(lightView, boundsCorner(sceneBounds, corner)).z);

    auto margin = (nearest - farthest) * 0.01f + 1e-3f;
    auto projection = Mat4::orthographic(x - radius,
                                         x + radius,
                                         y - radius,
                                         y + radius,
                                         -(nearest + margin),
                                         -(farthest - margin));

    return {projection * lightView, farDistance, texel, sphere};
}

float rowScale(const Mat4& matrix, int row)
{
    return length(Vec3 {matrix.at(0, row), matrix.at(1, row), matrix.at(2, row)});
}
} // namespace

Vector<ShadowSlot> assignShadowSlots(const Vector<PunctualLight>& lights)
{
    auto slots = Vector<ShadowSlot> {};
    auto directionals = 0;
    auto spots = 0;
    auto points = 0;

    for (const auto& light: lights)
    {
        auto slot = ShadowSlot {};

        if (light.castsShadows)
        {
            if (light.type == LightType::Directional && directionals < 1)
                slot = {ShadowKind::Directional, directionals++};
            else if (light.type == LightType::Spot && spots < maxSpotShadows)
                slot = {ShadowKind::Spot, spots++};
            else if (light.type == LightType::Point && points < maxPointShadows)
                slot = {ShadowKind::Point, points++};
        }

        slots.add(slot);
    }

    return slots;
}

Vector<float>
    cascadeSplits(float nearPlane, float farPlane, int cascadeCount, float blend)
{
    auto count = std::clamp(cascadeCount, 1, maxShadowCascades);
    auto nearest = std::max(nearPlane, 1e-4f);
    auto farthest = std::max(farPlane, nearest * 1.001f);
    auto mix = std::clamp(blend, 0.f, 1.f);

    auto splits = Vector<float> {};
    splits.add(nearest);

    for (int i = 1; i < count; ++i)
    {
        auto fraction = static_cast<float>(i) / static_cast<float>(count);
        auto logarithmic = nearest * std::pow(farthest / nearest, fraction);
        auto uniform = nearest + (farthest - nearest) * fraction;
        splits.add(mix * logarithmic + (1.f - mix) * uniform);
    }

    splits.add(farthest);
    return splits;
}

int cascadeIndexFor(float viewDepth, Span<const float> splits)
{
    auto cascades = std::max(static_cast<int>(splits.size()) - 1, 0);

    for (int i = 0; i < cascades; ++i)
        if (viewDepth <= splits[i + 1])
            return i;

    return cascades;
}

float shadowDistanceFor(const SceneCamera& camera,
                        const Bounds& sceneBounds,
                        float maxDistance)
{
    auto reach = camera.farPlane;

    if (maxDistance > 0.f)
        reach = std::min(reach, maxDistance);
    else if (!sceneBounds.empty())
    {
        auto farthest = 0.f;

        for (int corner = 0; corner < 8; ++corner)
            farthest = std::max(
                farthest, length(boundsCorner(sceneBounds, corner) - camera.eye));

        reach = std::min(reach, farthest);
    }

    return std::max(reach, camera.nearPlane * 2.f);
}

CascadeSliceSphere cascadeSliceSphere(const SceneCamera& camera,
                                      float aspectRatio,
                                      float nearDistance,
                                      float farDistance)
{
    auto tanHalf = std::tan(camera.verticalFov * 0.5f);
    auto diagonal = tanHalf * std::sqrt(1.f + aspectRatio * aspectRatio);
    auto nearOffset = nearDistance * diagonal;
    auto farOffset = farDistance * diagonal;
    auto depth = std::max(farDistance - nearDistance, 1e-6f);

    auto along = (farDistance * farDistance - nearDistance * nearDistance
                  + farOffset * farOffset - nearOffset * nearOffset)
                 / (2.f * depth);
    along = std::clamp(along, nearDistance, farDistance);

    auto toNear = along - nearDistance;
    auto toFar = farDistance - along;
    auto radius = std::max(std::sqrt(toNear * toNear + nearOffset * nearOffset),
                           std::sqrt(toFar * toFar + farOffset * farOffset));

    return {camera.eye + camera.forward() * along, radius};
}

Mat4 directionalLightView(const Vec3& direction)
{
    auto travel = normalize(direction);
    return Mat4::lookAt(Vec3 {}, travel, upFor(travel));
}

Vector<ShadowCascade> fitDirectionalCascades(const SceneCamera& camera,
                                             float aspectRatio,
                                             const Vec3& lightDirection,
                                             const Bounds& sceneBounds,
                                             const CascadeSettings& settings)
{
    auto reach = shadowDistanceFor(camera, sceneBounds, settings.maxDistance);
    auto splits = cascadeSplits(
        camera.nearPlane, reach, settings.cascadeCount, settings.splitBlend);
    auto lightView = directionalLightView(lightDirection);
    auto aspect = aspectRatio > 1e-4f ? aspectRatio : 1.f;

    auto cascades = Vector<ShadowCascade> {};

    for (int i = 0; i + 1 < splits.size(); ++i)
    {
        auto sphere = cascadeSliceSphere(camera, aspect, splits[i], splits[i + 1]);
        auto padding = i >= settings.firstPaddedCascade ? settings.padding : 0.f;
        cascades.add(fitCascade(sphere,
                                lightView,
                                sceneBounds,
                                settings.mapSize,
                                splits[i + 1],
                                std::max(padding, 0.f)));
    }

    return cascades;
}

bool cascadeCovers(const ShadowCascade& cascade, const CascadeSliceSphere& slice)
{
    const auto& matrix = cascade.viewProjection;
    auto centre = transformPoint(matrix, slice.centre);
    auto across = slice.radius * rowScale(matrix, 0);
    auto up = slice.radius * rowScale(matrix, 1);
    auto deep = slice.radius * rowScale(matrix, 2);

    return std::abs(centre.x) + across <= 1.f && std::abs(centre.y) + up <= 1.f
           && centre.z - deep >= 0.f && centre.z + deep <= 1.f;
}

bool cascadeStillFits(const ShadowCascade& earlier, const ShadowCascade& fitted)
{
    constexpr auto widestTexel = 1.05f;
    return earlier.texelWorldSize <= fitted.texelWorldSize * widestTexel
           && cascadeCovers(earlier, fitted.slice);
}

ShadowDepthRange localShadowRange(const PunctualLight& light,
                                  const Bounds& sceneBounds)
{
    auto farthest = 10.f;

    if (light.range > 0.f)
        farthest = light.range;
    else if (!sceneBounds.empty())
    {
        auto reach = 0.f;

        for (int corner = 0; corner < 8; ++corner)
            reach = std::max(
                reach, length(boundsCorner(sceneBounds, corner) - light.position));

        farthest = reach * 1.05f + 0.1f;
    }

    auto nearest = std::clamp(farthest * 0.002f, 0.02f, 0.25f);
    return {nearest, std::max(farthest, nearest * 10.f)};
}

float spotShadowFieldOfView(const PunctualLight& light)
{
    return std::clamp(light.outerConeAngle * 2.f + 0.1f, 0.1f, 2.8f);
}

Mat4 spotShadowViewProjection(const PunctualLight& light,
                              const ShadowDepthRange& range)
{
    auto travel = normalize(light.direction);
    auto view = Mat4::lookAt(light.position, light.position + travel, upFor(travel));
    auto projection = Mat4::perspective(
        1.f, spotShadowFieldOfView(light), range.nearPlane, range.farPlane);
    return projection * view;
}

Mat4 pointShadowFaceViewProjection(const Vec3& lightPosition,
                                   int face,
                                   const ShadowDepthRange& range)
{
    auto basis = cubeFaceBasis(face);
    auto rows =
        Array<Vec3, 3> {basis.right, basis.down * -1.f, basis.forward * -1.f};

    auto view = Mat4 {};

    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            view.at(column, row) = rows[row][column];

        view.at(3, row) = -dot(rows[row], lightPosition);
    }

    auto projection =
        Mat4::perspective(1.f, halfPi, range.nearPlane, range.farPlane);
    return projection * view;
}

float pointShadowDepth(float majorAxisDistance, const ShadowDepthRange& range)
{
    auto distance = std::max(majorAxisDistance, 1e-6f);
    auto nearest = range.nearPlane;
    auto farthest = range.farPlane;
    return farthest * (distance - nearest) / ((farthest - nearest) * distance);
}

float shadowDepthDistance(float depth, const ShadowDepthRange& range)
{
    auto nearest = range.nearPlane;
    auto farthest = range.farPlane;
    auto denominator = farthest - depth * (farthest - nearest);
    return farthest * nearest / std::max(denominator, 1e-6f);
}

float softShadowPenumbra(float receiverDistance,
                         float blockerDistance,
                         float lightSize)
{
    auto blocker = std::max(blockerDistance, 1e-4f);
    return std::max(receiverDistance - blocker, 0.f) * lightSize / blocker;
}

float softShadowPenumbraUv(float receiverDistance,
                           float blockerDistance,
                           float lightSize,
                           float texelWorldSizePerDistance,
                           float mapSize)
{
    auto mapWidth =
        std::max(receiverDistance * texelWorldSizePerDistance * mapSize, 1e-6f);
    return softShadowPenumbra(receiverDistance, blockerDistance, lightSize)
           / mapWidth;
}
} // namespace EACPModels
