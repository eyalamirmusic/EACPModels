#pragma once

#include "TraceTypes.h"

// A pinhole camera's rays, one per pixel through its centre, row 0 at the
// top: what a trace starts from when nothing has rasterised the scene first.
// The kernel and rayThrough() give the same rays.
namespace EACPModels::Blocks
{
struct TraceCamera
{
    static TraceCamera lookAt(const Vec3& eye,
                              const Vec3& target,
                              const Vec3& up,
                              float fovY,
                              float aspect);

    // The camera a view matrix (world to view, looking down -z) and a
    // perspective lens describe: what turns a G-buffer's view depth back
    // into a world position.
    static TraceCamera fromView(const Mat4& view, float fovY, float aspect);

    // The ray through the centre of pixel (x, y) of a width x height image,
    // normalised, from tMin 0 to tMax.
    TraceRay rayThrough(int x, int y, int width, int height) const;

    Vec3 eye;
    // To the image's centre, and from there to its right and top edges.
    Vec3 forward {0.f, 0.f, -1.f};
    Vec3 right {1.f, 0.f, 0.f};
    Vec3 up {0.f, 1.f, 0.f};
    float tMax = 1e30f;
};

// Writes width x height TraceRay records, pixel (x, y) at y * width + x, when
// dispatched over that grid.
struct CameraRayKernel final : GPU::ComputeProgram
{
    CameraRayKernel() { compile(); }

    void setCamera(const TraceCamera& camera);

    void define() override;

    GPU::Uniform<GPU::OutputBuffer> rays;
    GPU::Uniform<GPU::Float4> eye;
    GPU::Uniform<GPU::Float4> forward;
    GPU::Uniform<GPU::Float4> right;
    GPU::Uniform<GPU::Float4> up;

    EACP_SHADER(rays, eye, forward, right, up)
};
} // namespace EACPModels::Blocks
