#pragma once

#include "CameraRays.h"

// The surfaces traced rays start from, one per pixel of the trace grid, as
// two float4 records in a storage buffer, pixel (x, y) at y * width + x:
//   (normal, depth)          the unit world normal turned toward the viewer,
//                            and the view depth; -1 where nothing was drawn
//   (position, roughness)    the world position and perceptual roughness
// The first record is the guide TraceDenoiser steers by (guideStride 2).
//
// A G-buffer gives them (GBufferSurfaceKernel), at the trace grid's size,
// which may be smaller than the G-buffer's: each trace pixel reads the
// G-buffer texel under its centre. So do a camera's primary rays and their
// closest hits, where nothing was rasterised (HitSurfaceKernel), the depth
// then the hit's distance along its ray.
namespace EACPModels::Blocks
{
inline constexpr int traceSurfaceRecordCount = 2;

// A camera's basis as four float4 uniforms, for the kernels that turn a pixel
// and a depth into a world position: header-only, for the shader tool.
struct TraceCameraUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksTraceEye", eye);
        visitor("blocksTraceForward", forward);
        visitor("blocksTraceRight", right);
        visitor("blocksTraceUp", up);
    }

    void set(const TraceCamera& camera)
    {
        eye = Vec4 {camera.eye.x, camera.eye.y, camera.eye.z, 0.f};
        forward = Vec4 {camera.forward.x, camera.forward.y, camera.forward.z, 0.f};
        right = Vec4 {camera.right.x, camera.right.y, camera.right.z, 0.f};
        up = Vec4 {camera.up.x, camera.up.y, camera.up.z, 0.f};
    }

    // The world point at view depth `depth` behind normalised device
    // coordinates (ndcX, ndcY), y up.
    GPU::Float3 pointAt(const GPU::Float& ndcX,
                        const GPU::Float& ndcY,
                        const GPU::Float& depth) const
    {
        auto through = forward.xyz() + right.xyz() * ndcX + up.xyz() * ndcY;
        return eye.xyz() + through * depth;
    }

    GPU::Uniform<GPU::Float4> eye;
    GPU::Uniform<GPU::Float4> forward;
    GPU::Uniform<GPU::Float4> right;
    GPU::Uniform<GPU::Float4> up;
};

// A G-buffer (GBufferTargets' surface and motion targets) into surface
// records, dispatched over the trace grid. The camera is the one the
// G-buffer was drawn with (TraceCamera::fromView).
struct GBufferSurfaceKernel final : GPU::ComputeProgram
{
    GBufferSurfaceKernel();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        camera.visit(visitor);
        EACP_GPU_FIELDS(visitor, surfaceImage, motionImage, surfaces, fullSize)
    }

    void define() override;

    TraceCameraUniforms camera;
    GPU::Uniform<GPU::Texture2D> surfaceImage;
    GPU::Uniform<GPU::Texture2D> motionImage;
    GPU::Uniform<GPU::OutputBuffer> surfaces;
    // xy: the G-buffer's size in pixels.
    GPU::Uniform<GPU::Float4> fullSize;
};

// The same from a G-buffer of the front-most surfaces, see-through ones
// included, where they lie nearer than the opaque surfaces behind them
// (behindMotionImage, the motion target of a G-buffer of those alone, the same
// size): a surface nothing was drawn over reads as nothing drawn.
struct GBufferOverlaySurfaceKernel final : GPU::ComputeProgram
{
    GBufferOverlaySurfaceKernel();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        camera.visit(visitor);
        EACP_GPU_FIELDS(visitor,
                        surfaceImage,
                        motionImage,
                        behindMotionImage,
                        surfaces,
                        fullSize)
    }

    void define() override;

    TraceCameraUniforms camera;
    GPU::Uniform<GPU::Texture2D> surfaceImage;
    GPU::Uniform<GPU::Texture2D> motionImage;
    GPU::Uniform<GPU::Texture2D> behindMotionImage;
    GPU::Uniform<GPU::OutputBuffer> surfaces;
    // xy: the G-buffer's size in pixels.
    GPU::Uniform<GPU::Float4> fullSize;
};

// A camera's primary rays and their closest hits into surface records, one
// per ray, dispatched over the rays (the roughness written is 1).
struct HitSurfaceKernel final : GPU::ComputeProgram
{
    HitSurfaceKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> rays;
    GPU::Uniform<GPU::InputBuffer> hits;
    GPU::Uniform<GPU::OutputBuffer> surfaces;

    EACP_SHADER(rays, hits, surfaces)
};
} // namespace EACPModels::Blocks
