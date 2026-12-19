#pragma once

#include "../Common.h"

#include <cstdint>

// The random numbers and the directions traced rays are drawn with, twice:
// on the CPU, for tests and for a game that wants the same rays, and in a
// kernel, as the same arithmetic step for step. Directions are in a local
// frame whose z is the surface normal; TangentFrame turns them to world.
// Header and .cpp only, the .cpp a shader source, for the shader tool.
namespace EACPModels::Blocks
{
// A 32-bit hash (PCG's output permutation): neighbouring inputs give
// unrelated outputs, so a pixel, a sample and a frame index hashed together
// seed a ray.
std::uint32_t traceHash(std::uint32_t value);
GPU::UInt traceHash(const GPU::UInt& value);

// The hash's top 24 bits as a float in [0, 1).
float traceUnitFloat(std::uint32_t bits);
GPU::Float traceUnitFloat(const GPU::UInt& bits);

// Two uniform numbers for sample `sample` of pixel `pixel` in frame `frame`:
// the first from the seed, the second from the seed hashed again.
struct TraceRandomPair
{
    float first = 0.f;
    float second = 0.f;
};

TraceRandomPair traceRandomPair(std::uint32_t pixel,
                                std::uint32_t sample,
                                std::uint32_t frame,
                                std::uint32_t stream = 0);

struct ShaderRandomPair
{
    GPU::Float first;
    GPU::Float second;
};

ShaderRandomPair traceRandomPair(const GPU::UInt& pixel,
                                 const GPU::UInt& sample,
                                 const GPU::UInt& frame,
                                 unsigned stream = 0);

// An orthonormal frame around a unit normal (Duff et al. 2017), continuous
// everywhere but across the normal's z = 0.
struct TangentFrame
{
    Vec3 tangent;
    Vec3 bitangent;
    Vec3 normal;

    Vec3 toWorld(const Vec3& local) const;
    Vec3 toLocal(const Vec3& world) const;
};

TangentFrame tangentFrameOf(const Vec3& unitNormal);

struct ShaderTangentFrame
{
    GPU::Float3 tangent;
    GPU::Float3 bitangent;
    GPU::Float3 normal;

    GPU::Float3 toWorld(const GPU::Float3& local) const;
    GPU::Float3 toLocal(const GPU::Float3& world) const;
};

ShaderTangentFrame tangentFrameOf(const GPU::Float3& unitNormal);

// A cosine-weighted direction over the hemisphere around +z: pdf cos / pi.
Vec3 sampleCosineHemisphere(float u1, float u2);
GPU::Float3 sampleCosineHemisphere(const GPU::Float& u1, const GPU::Float& u2);

// A GGX microfacet normal drawn from the distribution of normals visible from
// viewLocal (Heitz 2018), with alpha the squared perceptual roughness. The
// reflection of the view about it is a GGX-sampled reflection ray.
Vec3 sampleGgxVisibleNormal(const Vec3& viewLocal, float alpha, float u1, float u2);
GPU::Float3 sampleGgxVisibleNormal(const GPU::Float3& viewLocal,
                                   const GPU::Float& alpha,
                                   const GPU::Float& u1,
                                   const GPU::Float& u2);

// A direction uniform over the cone around +z whose half angle has cosine
// cosMax: a soft shadow ray toward a distant light of that angular radius.
Vec3 sampleUniformCone(float cosMax, float u1, float u2);
GPU::Float3 sampleUniformCone(const GPU::Float& cosMax,
                              const GPU::Float& u1,
                              const GPU::Float& u2);

// A point uniform over the unit disk in the xy plane (concentric mapping,
// Shirley and Chiu 1997, which keeps strata together).
Vec2 sampleConcentricDisk(float u1, float u2);
GPU::Float2 sampleConcentricDisk(const GPU::Float& u1, const GPU::Float& u2);

// The mirror reflection of the unit direction `incoming` about `normal`.
Vec3 reflectAbout(const Vec3& incoming, const Vec3& normal);
} // namespace EACPModels::Blocks
