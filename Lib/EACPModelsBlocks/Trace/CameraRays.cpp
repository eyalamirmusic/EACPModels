#include "CameraRays.h"

#include "../Program/VectorPacking.h"

#include <cmath>

namespace EACPModels::Blocks
{
TraceCamera TraceCamera::lookAt(
    const Vec3& eye, const Vec3& target, const Vec3& up, float fovY, float aspect)
{
    auto forward = normalize(target - eye);
    auto right = normalize(cross(forward, up));
    auto trueUp = cross(right, forward);
    auto halfHeight = std::tan(fovY * 0.5f);

    auto camera = TraceCamera {};
    camera.eye = eye;
    camera.forward = forward;
    camera.right = right * (halfHeight * aspect);
    camera.up = trueUp * halfHeight;
    return camera;
}

TraceCamera TraceCamera::fromView(const Mat4& view, float fovY, float aspect)
{
    auto row = [&](int index)
    { return Vec3 {view.at(0, index), view.at(1, index), view.at(2, index)}; };

    auto toWorld = view.inverted();
    auto halfHeight = std::tan(fovY * 0.5f);

    auto camera = TraceCamera {};
    camera.eye = {toWorld.at(3, 0), toWorld.at(3, 1), toWorld.at(3, 2)};
    camera.forward = normalize(row(2) * -1.f);
    camera.right = normalize(row(0)) * (halfHeight * aspect);
    camera.up = normalize(row(1)) * halfHeight;
    return camera;
}

TraceRay TraceCamera::rayThrough(int x, int y, int width, int height) const
{
    auto u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width) * 2.f - 1.f;
    auto v = 1.f - (static_cast<float>(y) + 0.5f) / static_cast<float>(height) * 2.f;

    auto ray = TraceRay {};
    ray.origin = eye;
    ray.direction = normalize(forward + right * u + up * v);
    ray.tMin = 0.f;
    ray.tMax = tMax;
    return ray;
}

void CameraRayKernel::setCamera(const TraceCamera& camera)
{
    eye = withW(camera.eye, 0.f);
    forward = withW(camera.forward, camera.tMax);
    right = withW(camera.right, 0.f);
    up = withW(camera.up, 0.f);
}

void CameraRayKernel::define()
{
    using namespace eacp::GPU;

    auto p = threadPosition();
    auto width = gridWidth();
    auto height = gridHeight();
    auto u = (toFloat(p.x) + 0.5f) / toFloat(width) * 2.f - 1.f;
    auto v = 1.f - (toFloat(p.y) + 0.5f) / toFloat(height) * 2.f;
    auto direction = normalize(forward.xyz() + right.xyz() * u + up.xyz() * v);
    auto index = p.y * width + p.x;

    write(rays, index * 2u, float4(eye.xyz(), 0.f));
    write(rays, index * 2u + 1u, float4(direction, forward.w()));
}
} // namespace EACPModels::Blocks
