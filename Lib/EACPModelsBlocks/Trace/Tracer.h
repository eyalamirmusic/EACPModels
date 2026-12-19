#pragma once

#include "RayQueryTraceKernels.h"
#include "TraceTypes.h"

#include <cstdint>
#include <optional>

// The trace interface: geometry in, then rays in and hits out, recorded into
// a compute pass the caller opened. What comes before (writing the rays) and
// after (shading the hits, denoising, compositing) is the caller's:
//
//   auto tracer = makeTracer();
//   tracer->setScene(scene);                  // and updateInstances each frame
//   tracer->prepare(frame);                   // no pass open
//   auto pass = frame.beginCompute();
//   rayKernel.write(pass, rays);              // a TraceRay per pixel
//   tracer->trace(pass, TraceQuery::ClosestHit, {&rays, count}, hits);
//   shadeKernel.read(pass, hits);             // a TraceHit per ray
//
// The pass must be Serial (the default), so each dispatch sees the writes of
// the ones before it.
//
// It runs on eacp's ray queries: one refittable bottom-level acceleration
// structure per mesh with triangles and a refittable top level over the
// instances, traced by RayQueryClosestHitKernel and RayQueryAnyHitKernel.
// The structures are built on the GPU, so setScene and the updates only stage
// the work, and prepare records it. eacp picks the path when the structures
// are made (setScene) and the kernels prepared (the first prepare or trace):
// hardware ray queries where the device has them, its compute fallback
// otherwise.
namespace EACPModels::Blocks
{
// count TraceRay records at the start of buffer (a Storage buffer).
struct TraceRays
{
    const GPU::Buffer* buffer = nullptr;
    int count = 0;
};

// What a trace of count rays writes: count TraceHits for ClosestHit, count
// floats for AnyHit.
std::int64_t traceResultBytes(TraceQuery query, int count);

class Tracer
{
public:
    Tracer();
    ~Tracer();

    // Builds what is traced against, replacing what was there. False, building
    // nothing, when an instance's mask is above maxTraceMask.
    bool setScene(const TraceScene& scene);

    // The same instances, moved or with new ids or masks: refitted, not
    // rebuilt. False when they are not the same instances (setScene then), or
    // when a mask is above maxTraceMask, changing nothing.
    bool updateInstances(Span<const TraceInstance> instances);

    // A mesh's vertices moved: refitted, not rebuilt.
    bool updateMeshPositions(int mesh, Span<const Vec3> positions);

    // Records what setScene, updateInstances and updateMeshPositions left to
    // build on the GPU, into a frame or command buffer with no pass open: call
    // it after them and before the pass that traces.
    void prepare(GPU::Frame& frame);
    void prepare(GPU::CommandBuffer& commands);

    // Whether a trace would run: the kernels built, a scene set and prepared.
    bool isReady() const;

    // Records the query over the rays into the pass, writing results (at least
    // traceResultBytes(query, rays.count) of a Storage buffer).
    void trace(GPU::ComputePass& pass,
               TraceQuery query,
               const TraceRays& rays,
               const GPU::Buffer& results,
               const TraceOptions& options = {});

private:
    enum class Work
    {
        None,
        Refit,
        Build
    };

    struct MeshGeometry
    {
        int firstVertex = 0;
        int vertexCount = 0;
        int firstTriangle = 0;
        int triangleCount = 0;
        OwningPointer<GPU::BottomLevelAccelerationStructure> structure;
        Work work = Work::None;
    };

    bool prepareKernels();
    void makeMeshStructures();
    void placeInstances();
    void writeInstanceRecords();

    template <typename Recording>
    void record(Recording& recording);

    template <typename Kernel>
    void dispatchChunk(GPU::ComputePass& pass,
                       Kernel& kernel,
                       const GPU::BufferRange& rays,
                       const GPU::BufferRange& results,
                       int count,
                       const TraceOptions& options);

    Vector<TraceInstance> instances;
    // The instances the top level holds: those whose mesh has triangles.
    Vector<int> placed;
    Vector<MeshGeometry> meshes;
    Vector<GPU::AccelerationStructureInstance> structureInstances;
    OwningPointer<GPU::BottomLevelAccelerationStructure> emptyMesh;
    OwningPointer<GPU::TopLevelAccelerationStructure> topLevel;
    Work topLevelWork = Work::None;
    bool hasScene = false;

    std::optional<GPU::Buffer> positions;
    std::optional<GPU::Buffer> indices;
    std::optional<GPU::Buffer> instanceRows;
    std::optional<GPU::Buffer> instanceBases;
    std::optional<GPU::Buffer> emptyMeshVertices;

    OwningPointer<RayQueryClosestHitKernel> closestHit;
    OwningPointer<RayQueryAnyHitKernel> anyHit;
};

// A tracer on GPU::Device::shared(), or null without a device.
OwningPointer<Tracer> makeTracer();
} // namespace EACPModels::Blocks
