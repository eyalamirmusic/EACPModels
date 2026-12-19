#pragma once

#include "../Common.h"

#include <cstdint>
#include <limits>

// What the tracer takes and gives: rays in, hits (or visibility) out, laid out
// as the storage buffers the GPU reads and writes, so a ray written by any
// kernel and a hit read by any kernel mean the same bytes.
namespace EACPModels::Blocks
{
// One triangle mesh, in its own object space: three indices per triangle.
struct TraceMesh
{
    Vector<Vec3> positions;
    Vector<std::uint32_t> indices;

    int triangleCount() const { return indices.size() / 3; }
};

// Masks have eight bits, as an acceleration structure's instances do: a
// tracer refuses instances with a mask above this, and a ray's higher bits
// can match nothing.
inline constexpr std::uint32_t maxTraceMask = 0xffu;

// A placed mesh. id is what a hit reports as its instance (DXR's InstanceID);
// a ray only sees instances whose mask shares a bit with the ray's.
struct TraceInstance
{
    Mat4 transform;
    int mesh = 0;
    std::uint32_t id = 0;
    std::uint32_t mask = maxTraceMask;
};

inline bool haveTraceableMasks(Span<const TraceInstance> instances)
{
    for (const auto& instance: instances)
        if (instance.mask > maxTraceMask)
            return false;

    return true;
}

// The geometry a tracer is built over: meshes, and instances placing them.
struct TraceScene
{
    Vector<TraceMesh> meshes;
    Vector<TraceInstance> instances;
};

// A ray as a buffer holds it: two float4 records, (origin, tMin) then
// (direction, tMax). The direction need not be normalised; distances are in
// units of its length. A ray with tMax <= tMin is inactive and misses.
struct TraceRay
{
    Vec3 origin;
    float tMin = 0.f;
    Vec3 direction {0.f, 0.f, -1.f};
    float tMax = std::numeric_limits<float>::max();
};

static_assert(sizeof(TraceRay) == 32);

// A closest hit as a buffer holds it: two float4 records, (normal, distance)
// then (u, v, triangle, instance). The normal is the triangle's geometric
// normal in world space, normalised, facing the side its winding makes the
// front (counter-clockwise), not turned toward the ray. u and v weight the
// triangle's second and third vertices. triangle is the index into its mesh's
// triangles and instance the instance's id; both are stored as floats, exact
// below 2^24. A miss has distance -1 and triangle and instance -1.
struct TraceHit
{
    Vec3 normal;
    float distance = -1.f;
    float u = 0.f;
    float v = 0.f;
    float triangle = -1.f;
    float instance = -1.f;

    bool isHit() const { return distance >= 0.f; }
    int triangleIndex() const { return static_cast<int>(triangle); }
    int instanceId() const { return static_cast<int>(instance); }
};

static_assert(sizeof(TraceHit) == 32);

// The two kinds of query: the closest hit along each ray, written as a
// TraceHit, or whether anything at all is hit, written as one float per ray
// (1 when nothing is in the way, 0 when something is): what shadow and
// ambient-occlusion rays ask.
enum class TraceQuery
{
    ClosestHit,
    AnyHit
};

// Per-trace options: which instances the rays see.
struct TraceOptions
{
    std::uint32_t mask = maxTraceMask;
};
} // namespace EACPModels::Blocks
