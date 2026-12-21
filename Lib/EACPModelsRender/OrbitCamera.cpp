#include "OrbitCamera.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace EACPModels::Render
{
namespace
{
constexpr auto minimumDistance = 0.05f;

bool isInside(const Bounds& room, const Vec3& point)
{
    for (int axis = 0; axis < 3; ++axis)
        if (point[axis] < room.minimum[axis] || point[axis] > room.maximum[axis])
            return false;

    return true;
}

Vec3 clampInto(const Bounds& room, const Vec3& point)
{
    return min(max(point, room.minimum), room.maximum);
}

float distanceToLeave(const Bounds& room, const Vec3& from, const Vec3& direction)
{
    constexpr auto parallel = 1e-6f;
    auto nearest = std::numeric_limits<float>::max();

    for (int axis = 0; axis < 3; ++axis)
    {
        auto step = direction[axis];

        if (step > parallel)
            nearest = std::min(nearest, (room.maximum[axis] - from[axis]) / step);
        else if (step < -parallel)
            nearest = std::min(nearest, (room.minimum[axis] - from[axis]) / step);
    }

    return std::max(nearest, 0.f);
}
} // namespace

Bounds insetBounds(const Bounds& bounds, float margin)
{
    if (bounds.empty())
        return bounds;

    auto centre = bounds.centre();
    auto inset = Vec3 {margin, margin, margin};
    auto result = Bounds {};
    result.minimum = min(bounds.minimum + inset, centre);
    result.maximum = max(bounds.maximum - inset, centre);
    return result;
}

void OrbitCamera::frame(const Bounds& bounds)
{
    if (bounds.empty())
    {
        target = Vec3 {};
        distance = 3.f;
        nearPlane = 0.01f;
        farPlane = 1000.f;
        return;
    }

    target = bounds.centre();
    auto radius = std::max(length(bounds.size()) * 0.5f, 1e-3f);
    auto halfFov = std::max(verticalFov * 0.5f, 0.05f);
    distance = (radius / std::sin(halfFov)) * 1.15f;
    nearPlane = std::max(radius * 0.01f, 1e-4f);
    farPlane = std::max(distance + radius * 100.f, nearPlane + 10.f);
}

void OrbitCamera::frame(const Bounds& bounds, const OrbitFraming& framing)
{
    frame(bounds);
    yaw = framing.yaw;
    pitch = framing.pitch;
    distance *= framing.zoom;
}

void OrbitCamera::lookAlong(const SceneCamera& camera)
{
    auto forward = camera.forward();
    target = camera.eye + forward * distance;
    yaw = std::atan2(-forward.x, -forward.z);
    pitch = std::asin(std::clamp(-forward.y, -1.f, 1.f));
}

bool OrbitCamera::hasSameViewAs(const OrbitCamera& other) const
{
    return target == other.target && yaw == other.yaw && pitch == other.pitch
           && distance == other.distance;
}

void OrbitCamera::orbit(float deltaX, float deltaY)
{
    constexpr auto sensitivity = 0.008f;
    constexpr auto maxPitch = 1.553343f;
    yaw -= deltaX * sensitivity;
    pitch = std::clamp(pitch + deltaY * sensitivity, -maxPitch, maxPitch);
}

void OrbitCamera::pan(float deltaX, float deltaY, float viewportHeight)
{
    auto safeHeight = std::max(viewportHeight, 1.f);
    auto worldHeight = 2.f * distance * std::tan(verticalFov * 0.5f);
    auto unitsPerPixel = worldHeight / safeHeight;

    auto forward = normalize(target - eyePosition());
    auto right = normalize(cross(forward, Vec3 {0.f, 1.f, 0.f}));
    auto up = cross(right, forward);

    target -= right * (deltaX * unitsPerPixel);
    target += up * (deltaY * unitsPerPixel);
}

void OrbitCamera::dolly(float factor)
{
    if (factor <= 0.f)
        return;

    distance = std::clamp(distance * factor, minimumDistance, 100000.f);
    fitClipPlanesToDistance();
}

void OrbitCamera::fitClipPlanesToDistance()
{
    nearPlane = std::max(distance * 0.002f, 1e-4f);
    farPlane = std::max(distance * 200.f, nearPlane + 10.f);
}

void OrbitCamera::keepInside(const Bounds& room)
{
    if (room.empty())
        return;

    auto startDistance = distance;
    auto eye = eyePosition();
    auto towardsEye = (eye - target) / distance;

    if (!isInside(room, target) && isInside(room, eye))
    {
        distance =
            std::max(distanceToLeave(room, eye, -towardsEye), minimumDistance);
        target = eye - towardsEye * distance;
    }

    target = clampInto(room, target);
    auto reach = distanceToLeave(room, target, towardsEye);

    if (reach < minimumDistance)
    {
        target = clampInto(room, target - towardsEye * (minimumDistance - reach));
        reach = distanceToLeave(room, target, towardsEye);
    }

    if (reach < distance)
        distance = std::max(reach, minimumDistance);

    if (distance != startDistance)
        fitClipPlanesToDistance();
}

Vec3 OrbitCamera::eyePosition() const
{
    auto cosPitch = std::cos(pitch);
    auto offset =
        Vec3 {std::sin(yaw) * cosPitch, std::sin(pitch), std::cos(yaw) * cosPitch};
    return target + offset * distance;
}

Mat4 OrbitCamera::viewMatrix() const
{
    return Mat4::lookAt(eyePosition(), target, Vec3 {0.f, 1.f, 0.f});
}

Mat4 OrbitCamera::projectionMatrix(float aspectRatio) const
{
    auto safeAspect = aspectRatio > 1e-4f ? aspectRatio : 1.f;
    return Mat4::perspective(safeAspect, verticalFov, nearPlane, farPlane);
}

Mat4 OrbitCamera::viewProjectionMatrix(float aspectRatio) const
{
    return projectionMatrix(aspectRatio) * viewMatrix();
}

SceneCamera OrbitCamera::sceneCamera() const
{
    return {viewMatrix(), eyePosition(), verticalFov, nearPlane, farPlane};
}

SceneCamera framedCamera(const Bounds& bounds, const OrbitFraming& framing)
{
    auto orbit = OrbitCamera {};
    orbit.frame(bounds, framing);
    return orbit.sceneCamera();
}
} // namespace EACPModels::Render
