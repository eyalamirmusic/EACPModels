#pragma once

#include "TraceTypes.h"

// The tracer's kernels: one thread per ray, one eacp ray query each,
// hardware where the device has it and eacp's compute fallback otherwise.
// They read two float4 records a ray (a TraceRay) and write a TraceHit, or
// one visibility float, a result.
//
// A ray query reports no normal, so the closest-hit kernel rebuilds the
// geometric one from the hit triangle's corners: every mesh's positions, packed
// three floats a vertex, and indices, three a triangle, in one buffer each;
// for each instance, the three rows of its world-to-object matrix in
// instances, and (first vertex, first triangle, id, 0) in instanceBases. The
// acceleration structure's instance id is the instance's place in those.
namespace EACPModels::Blocks
{
struct RayQueryClosestHitKernel final : GPU::ComputeProgram
{
    RayQueryClosestHitKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> rays;
    GPU::Uniform<GPU::AccelerationStructure> scene;
    GPU::Uniform<GPU::InputBuffer> positions;
    GPU::Uniform<GPU::UIntInputBuffer> indices;
    GPU::Uniform<GPU::InputBuffer> instances;
    GPU::Uniform<GPU::UIntInputBuffer> instanceBases;
    GPU::Uniform<GPU::OutputBuffer> results;
    GPU::Uniform<GPU::UInt> rayMask;

    EACP_SHADER(
        rays, scene, positions, indices, instances, instanceBases, results, rayMask)
};

struct RayQueryAnyHitKernel final : GPU::ComputeProgram
{
    RayQueryAnyHitKernel() { compile(); }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> rays;
    GPU::Uniform<GPU::AccelerationStructure> scene;
    GPU::Uniform<GPU::OutputBuffer> results;
    GPU::Uniform<GPU::UInt> rayMask;

    EACP_SHADER(rays, scene, results, rayMask)
};
} // namespace EACPModels::Blocks
