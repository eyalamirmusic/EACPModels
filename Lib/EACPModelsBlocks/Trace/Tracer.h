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
    // rebuilt, and only where one differs, so passing them all every frame
    // costs nothing while nothing moves. False when they are not the same
    // instances (setScene then), or when a mask is above maxTraceMask,
    // changing nothing.
    bool updateInstances(Span<const TraceInstance> instances);

    // A mesh's vertices moved: refitted, not rebuilt.
    bool updateMeshPositions(int mesh, Span<const Vec3> positions);

    // Records what setScene, updateInstances and updateMeshPositions left to
    // build on the GPU, into a frame or command buffer with no pass open: call
    // it after them and before the pass that traces, in every frame that
    // traces, since each frame in flight reads instance records of its own.
    // Preparing a frame never waits for the ones before it; preparing a
    // command buffer does when an instance changed.
    void prepare(GPU::Frame& frame);
    void prepare(GPU::CommandBuffer& commands);

    // How many instances' records the last prepare wrote.
    int instanceRecordsWritten() const { return recordsWritten; }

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

    // What the closest-hit kernel rebuilds an instance's normals from.
    struct InstanceRows
    {
        Vec4 rows[3];
    };

    // And its vertices, triangles and id.
    struct InstanceBases
    {
        std::uint32_t firstVertex = 0;
        std::uint32_t firstTriangle = 0;
        std::uint32_t id = 0;
        std::uint32_t unused = 0;
    };

    // The records of work submitted outside a frame, which has no frame to
    // tell what the GPU is done reading.
    struct OrderedRecords
    {
        std::optional<GPU::Buffer> buffer;
        std::uint64_t copied = 0;
    };

    bool prepareKernels();
    void makeMeshStructures();
    void placeInstances();
    void placeMostSharedMeshesFirst();
    void writeInstanceRecords();
    void writeInstanceRecord(int place);
    void syncInstanceRecords(GPU::Frame& frame);
    void syncInstanceRecords(GPU::CommandBuffer& commands);

    template <typename T>
    static const GPU::Buffer* copyOrdered(OrderedRecords& target,
                                          const GPU::RetainedInstances<T>& source);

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
    std::optional<GPU::Buffer> emptyMeshVertices;

    // One buffer per frame in flight each, written only where they changed.
    GPU::RetainedInstances<InstanceRows> instanceRows;
    GPU::RetainedInstances<InstanceBases> instanceBases;
    OrderedRecords orderedRows;
    OrderedRecords orderedBases;
    const GPU::Buffer* boundRows = nullptr;
    const GPU::Buffer* boundBases = nullptr;
    int recordsWritten = 0;

    OwningPointer<RayQueryClosestHitKernel> closestHit;
    OwningPointer<RayQueryAnyHitKernel> anyHit;
};

// A tracer on GPU::Device::shared(), or null without a device.
OwningPointer<Tracer> makeTracer();
} // namespace EACPModels::Blocks
