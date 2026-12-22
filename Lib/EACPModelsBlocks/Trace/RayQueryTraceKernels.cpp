#include "RayQueryTraceKernels.h"

namespace EACPModels::Blocks
{
namespace
{
using namespace eacp::GPU;

struct QueriedRay
{
    RayDescription description;
    Bool active;
};

// A ray with tMax <= tMin is inactive and misses: no query runs for it.
QueriedRay readRay(const InputBuffer& rays, const UInt& ray)
{
    auto originRecord = rays.read4(ray * 2u);
    auto directionRecord = rays.read4(ray * 2u + 1u);
    auto tMin = originRecord.w();
    auto tMax = directionRecord.w();
    return {{originRecord.xyz(), tMin, directionRecord.xyz(), max(tMax, tMin)},
            tMin < tMax};
}
} // namespace

void RayQueryClosestHitKernel::define()
{
    auto ray = threadId();
    auto queried = readRay(rays, ray);

    auto writeHit = [&](const RayQueryHit& hit)
    {
        auto record = var(hit.instanceId);
        auto bases = instanceBases.read4(record.get());
        auto corners = indices.read3(bases.y() + hit.primitiveIndex);
        auto v0 = positions.read3(bases.x() + corners.x());
        auto v1 = positions.read3(bases.x() + corners.y());
        auto v2 = positions.read3(bases.x() + corners.z());
        auto objectNormal = cross(v1 - v0, v2 - v0);
        auto normal =
            instances.read4(record.get() * 3u).xyz() * objectNormal.x()
            + instances.read4(record.get() * 3u + 1u).xyz() * objectNormal.y()
            + instances.read4(record.get() * 3u + 2u).xyz() * objectNormal.z();
        write(results, ray * 2u, float4(normalize(normal), hit.distance));
        write(results,
              ray * 2u + 1u,
              float4(hit.barycentrics.x(),
                     hit.barycentrics.y(),
                     toFloat(hit.primitiveIndex),
                     toFloat(bases.z())));
    };

    auto writeMiss = [&]
    {
        write(results, ray * 2u, float4(constant(0.f), 0.f, 0.f, -1.f));
        write(results, ray * 2u + 1u, float4(constant(0.f), 0.f, -1.f, -1.f));
    };

    auto traceActive = [&]
    {
        auto hit = traceRay(scene, queried.description, rayMask);
        ifThen(hit.hit, [&] { writeHit(hit); }, writeMiss);
    };

    ifThen(queried.active, traceActive, writeMiss);
}

void RayQueryAnyHitKernel::define()
{
    auto ray = threadId();
    auto queried = readRay(rays, ray);
    auto visible = var(constant(1.f));

    auto traceActive = [&]
    {
        auto blocked = traceRay(scene,
                                queried.description,
                                rayMask,
                                RayQueryOptions {.acceptFirstHit = true});
        visible = select(blocked.hit, constant(0.f), constant(1.f));
    };

    ifThen(queried.active, traceActive);
    write(results, ray, visible.get());
}
} // namespace EACPModels::Blocks
