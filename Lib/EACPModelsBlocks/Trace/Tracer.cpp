#include "Tracer.h"

#include "../Program/VectorPacking.h"

#include <algorithm>

namespace EACPModels::Blocks
{
namespace
{
static_assert(sizeof(Vec3) == 3 * sizeof(float));

constexpr auto traceVertexBytes = static_cast<std::int64_t>(sizeof(Vec3));
constexpr auto triangleBytes = static_cast<std::int64_t>(3 * sizeof(std::uint32_t));

// WebGPU's default limit of 65535 groups per dimension, at the stock 64
// threads a group, which eacp's compute fallback runs under.
constexpr auto maxRaysPerDispatch = 65535 * 64;

template <typename T>
GPU::Buffer storageOf(const Vector<T>& values)
{
    if (values.empty())
        return GPU::Device::shared().makeBuffer(Vector<T> {T {}},
                                                GPU::BufferUsage::Storage);

    return GPU::Device::shared().makeBuffer(values, GPU::BufferUsage::Storage);
}

bool valid(const std::optional<GPU::Buffer>& buffer)
{
    return buffer.has_value() && buffer->isValid();
}

bool sameInstance(const TraceInstance& a, const TraceInstance& b)
{
    return a.id == b.id && a.mask == b.mask
           && std::equal(
               a.transform.data(), a.transform.data() + 16, b.transform.data());
}

OwningPointer<GPU::BottomLevelAccelerationStructure>
    makeMeshStructure(const GPU::BufferRange& vertices,
                      int vertexCount,
                      const GPU::BufferRange& indices,
                      int triangleCount)
{
    auto run = GPU::RayTracingTriangles {};
    run.vertices = vertices;
    run.vertexCount = vertexCount;
    run.vertexStride = traceVertexBytes;

    if (indices.buffer != nullptr)
    {
        run.indices = indices;
        run.indexCount = triangleCount * 3;
    }

    return makeOwned<GPU::BottomLevelAccelerationStructure>(
        GPU::Device::shared(),
        Span<const GPU::RayTracingTriangles> {&run, 1},
        GPU::AccelerationStructureUsage::Refittable);
}
} // namespace

std::int64_t traceResultBytes(TraceQuery query, int count)
{
    auto perRay = query == TraceQuery::ClosestHit ? sizeof(TraceHit) : sizeof(float);
    return static_cast<std::int64_t>(perRay) * count;
}

OwningPointer<Tracer> makeTracer()
{
    if (!GPU::Device::shared().isValid())
        return {};

    return makeOwned<Tracer>();
}

Tracer::Tracer() = default;
Tracer::~Tracer() = default;

bool Tracer::prepareKernels()
{
    if (!closestHit)
    {
        closestHit = makeOwned<RayQueryClosestHitKernel>();
        closestHit->prepare();
        anyHit = makeOwned<RayQueryAnyHitKernel>();
        anyHit->prepare();
    }

    return closestHit->isValid() && anyHit->isValid();
}

bool Tracer::setScene(const TraceScene& scene)
{
    if (!haveTraceableMasks(scene.instances))
        return false;

    hasScene = false;
    topLevel = {};
    emptyMesh = {};
    meshes.clear();
    instances = scene.instances;

    auto allPositions = Vector<Vec3> {};
    auto allIndices = Vector<std::uint32_t> {};

    for (const auto& mesh: scene.meshes)
    {
        auto geometry = MeshGeometry {};
        geometry.firstVertex = allPositions.size();
        geometry.vertexCount = mesh.positions.size();
        geometry.firstTriangle = allIndices.size() / 3;
        geometry.triangleCount = mesh.triangleCount();

        for (const auto& position: mesh.positions)
            allPositions.add(position);

        for (int i = 0; i < mesh.triangleCount() * 3; ++i)
            allIndices.add(mesh.indices[i]);

        meshes.add(std::move(geometry));
    }

    positions = storageOf(allPositions);
    indices = storageOf(allIndices);

    if (!valid(positions) || !valid(indices))
        return false;

    makeMeshStructures();
    placeInstances();
    writeInstanceRecords();

    topLevel = makeOwned<GPU::TopLevelAccelerationStructure>(
        GPU::Device::shared(),
        static_cast<int>(structureInstances.size()),
        GPU::AccelerationStructureUsage::Refittable);
    topLevelWork = Work::Build;

    auto structuresValid =
        std::ranges::all_of(structureInstances,
                            [](const GPU::AccelerationStructureInstance& instance)
                            { return instance.geometry->isValid(); });

    hasScene = structuresValid && topLevel->isValid();
    return hasScene;
}

void Tracer::makeMeshStructures()
{
    for (auto& mesh: meshes)
    {
        if (mesh.triangleCount <= 0 || mesh.vertexCount <= 0)
            continue;

        mesh.structure = makeMeshStructure({&*positions,
                                            mesh.firstVertex * traceVertexBytes,
                                            mesh.vertexCount * traceVertexBytes},
                                           mesh.vertexCount,
                                           {&*indices,
                                            mesh.firstTriangle * triangleBytes,
                                            mesh.triangleCount * triangleBytes},
                                           mesh.triangleCount);
        mesh.work = Work::Build;
    }
}

// eacp looks each instance's structure up among those the top level refers to,
// from the first one placed, every time it is refitted: a crowd placed after
// hundreds of single meshes takes milliseconds of every frame.
void Tracer::placeMostSharedMeshesFirst()
{
    auto uses = Vector<int> {};
    uses.resize(meshes.size(), 0);

    for (auto index: placed)
        ++uses[instances[index].mesh];

    std::ranges::stable_sort(placed,
                             [&](int a, int b)
                             {
                                 auto meshA = instances[a].mesh;
                                 auto meshB = instances[b].mesh;
                                 return uses[meshA] != uses[meshB]
                                            ? uses[meshA] > uses[meshB]
                                            : meshA < meshB;
                             });
}

// The instances whose mesh has triangles, each placed with its place among
// them as its id; with none, one instance of a single collapsed triangle that
// no ray's mask sees, so there is still a scene to bind and every ray misses.
void Tracer::placeInstances()
{
    placed.clear();
    structureInstances.clear();

    for (int i = 0; i < instances.size(); ++i)
    {
        auto mesh = instances[i].mesh;

        if (mesh >= 0 && mesh < meshes.size() && meshes[mesh].structure)
            placed.add(i);
    }

    placeMostSharedMeshesFirst();

    for (int i = 0; i < placed.size(); ++i)
    {
        const auto& instance = instances[placed[i]];
        structureInstances.add({instance.transform,
                                meshes[instance.mesh].structure.get(),
                                static_cast<std::uint32_t>(i),
                                instance.mask});
    }

    if (!placed.empty())
        return;

    emptyMeshVertices = storageOf(Vector<Vec3> {Vec3 {}, Vec3 {}, Vec3 {}});
    emptyMesh =
        makeMeshStructure(GPU::BufferRange::of(*emptyMeshVertices), 3, {}, 1);
    structureInstances.add({Mat4 {}, emptyMesh.get(), 0u, 0u});
}

// The records the closest-hit kernel rebuilds normals and ids from, in the
// order structureInstances places them.
void Tracer::writeInstanceRecords()
{
    instanceRows.clear();
    instanceBases.clear();
    orderedRows = {};
    orderedBases = {};
    boundRows = nullptr;
    boundBases = nullptr;

    for (int i = 0; i < placed.size(); ++i)
        writeInstanceRecord(i);

    if (placed.empty())
    {
        instanceRows.add(InstanceRows {});
        instanceBases.add(InstanceBases {});
    }
}

void Tracer::writeInstanceRecord(int place)
{
    const auto& instance = instances[placed[place]];
    const auto& mesh = meshes[instance.mesh];
    auto toObject = instance.transform.inverted();

    auto rows = InstanceRows {};

    for (int row = 0; row < 3; ++row)
        rows.rows[row] = rowOf(toObject, row);

    auto bases = InstanceBases {static_cast<std::uint32_t>(mesh.firstVertex),
                                static_cast<std::uint32_t>(mesh.firstTriangle),
                                instance.id};

    instanceRows.write(place, &rows, 1);
    instanceBases.write(place, &bases, 1);
}

void Tracer::syncInstanceRecords(GPU::Frame&)
{
    boundRows = instanceRows.sync();
    boundBases = instanceBases.sync();
    recordsWritten =
        std::max(instanceRows.lastUploadCount(), instanceBases.lastUploadCount());
}

void Tracer::syncInstanceRecords(GPU::CommandBuffer&)
{
    auto changed = orderedRows.copied < instanceRows.getLatestWrite()
                   || orderedBases.copied < instanceBases.getLatestWrite();
    recordsWritten = changed ? instanceRows.size() : 0;
    boundRows = copyOrdered(orderedRows, instanceRows);
    boundBases = copyOrdered(orderedBases, instanceBases);
}

template <typename T>
const GPU::Buffer* Tracer::copyOrdered(OrderedRecords& target,
                                       const GPU::RetainedInstances<T>& source)
{
    auto bytes = static_cast<std::int64_t>(source.size() * sizeof(T));

    if (!valid(target.buffer))
        target.buffer = GPU::Device::shared().makeBuffer(
            source.data(), bytes, GPU::BufferUsage::Storage);
    else if (target.copied < source.getLatestWrite())
        target.buffer->update(source.data(), bytes);

    target.copied = source.getLatestWrite();
    return &*target.buffer;
}

bool Tracer::updateInstances(Span<const TraceInstance> updated)
{
    if (!hasScene || static_cast<int>(updated.size()) != instances.size()
        || !haveTraceableMasks(updated))
        return false;

    for (int i = 0; i < instances.size(); ++i)
        if (updated[i].mesh != instances[i].mesh)
            return false;

    for (int i = 0; i < placed.size(); ++i)
    {
        auto index = placed[i];

        if (sameInstance(updated[index], instances[index]))
            continue;

        instances[index] = updated[index];
        structureInstances[i].transform = instances[index].transform;
        structureInstances[i].mask = instances[index].mask;
        writeInstanceRecord(i);
        topLevelWork = std::max(topLevelWork, Work::Refit);
    }

    return true;
}

bool Tracer::updateMeshPositions(int mesh, Span<const Vec3> moved)
{
    if (!hasScene || mesh < 0 || mesh >= meshes.size())
        return false;

    auto& geometry = meshes[mesh];

    if (!geometry.structure
        || static_cast<int>(moved.size()) != geometry.vertexCount)
        return false;

    positions->update(moved.data(),
                      geometry.vertexCount * traceVertexBytes,
                      geometry.firstVertex * traceVertexBytes);
    geometry.work = std::max(geometry.work, Work::Refit);
    topLevelWork = std::max(topLevelWork, Work::Refit);
    return true;
}

template <typename Recording>
void Tracer::record(Recording& recording)
{
    if (!hasScene)
        return;

    prepareKernels();
    syncInstanceRecords(recording);

    auto recordWork = [&](auto& structure, Work work, auto&&... instancesToPlace)
    {
        if (work == Work::Build)
            recording.build(structure, instancesToPlace...);
        else if (work == Work::Refit)
            recording.refit(structure, instancesToPlace...);
    };

    for (auto& mesh: meshes)
    {
        if (mesh.structure)
            recordWork(*mesh.structure, mesh.work);

        mesh.work = Work::None;
    }

    if (emptyMesh && !emptyMesh->isBuilt())
        recording.build(*emptyMesh);

    recordWork(*topLevel,
               topLevelWork,
               Span<const GPU::AccelerationStructureInstance> {
                   structureInstances.data(),
                   static_cast<std::size_t>(structureInstances.size())});
    topLevelWork = Work::None;
}

void Tracer::prepare(GPU::Frame& frame)
{
    record(frame);
}

void Tracer::prepare(GPU::CommandBuffer& commands)
{
    record(commands);
}

bool Tracer::isReady() const
{
    return hasScene && topLevelWork == Work::None && topLevel->isBuilt()
           && boundRows != nullptr && boundBases != nullptr && closestHit
           && closestHit->isValid() && anyHit->isValid();
}

void Tracer::trace(GPU::ComputePass& pass,
                   TraceQuery query,
                   const TraceRays& rays,
                   const GPU::Buffer& results,
                   const TraceOptions& options)
{
    if (rays.buffer == nullptr || rays.count <= 0 || !prepareKernels() || !isReady())
        return;

    for (int first = 0; first < rays.count; first += maxRaysPerDispatch)
    {
        auto count = std::min(maxRaysPerDispatch, rays.count - first);
        auto rayBytes = static_cast<std::int64_t>(sizeof(TraceRay));
        auto resultBytes = traceResultBytes(query, 1);
        auto rayRange =
            GPU::BufferRange {rays.buffer, first * rayBytes, count * rayBytes};
        auto resultRange =
            GPU::BufferRange {&results, first * resultBytes, count * resultBytes};

        if (query == TraceQuery::ClosestHit)
        {
            closestHit->positions = *positions;
            closestHit->indices = *indices;
            closestHit->instances = *boundRows;
            closestHit->instanceBases = *boundBases;
            dispatchChunk(pass, *closestHit, rayRange, resultRange, count, options);
        }
        else
        {
            dispatchChunk(pass, *anyHit, rayRange, resultRange, count, options);
        }
    }
}

template <typename Kernel>
void Tracer::dispatchChunk(GPU::ComputePass& pass,
                           Kernel& kernel,
                           const GPU::BufferRange& rays,
                           const GPU::BufferRange& results,
                           int count,
                           const TraceOptions& options)
{
    kernel.rays = rays;
    kernel.scene = *topLevel;
    kernel.results = results;
    kernel.rayMask = options.mask;
    pass.dispatch(kernel, count);
}
} // namespace EACPModels::Blocks
