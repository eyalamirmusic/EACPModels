#pragma once

#include "TraceTypes.h"

// Shading where a traced ray lands: the radiance a reflection ray brings
// back. Materials are simplified to
// what a ray needs from a distance - a base colour, metalness, roughness and
// emission per instance, no textures - lit by the trace lights (TraceLights.h)
// unshadowed and by the environment, which a ray that misses sees.
namespace EACPModels::Blocks
{
// A traced instance's material, indexed by its TraceInstance::id.
struct TraceMaterial
{
    Vec3 baseColour {1.f, 1.f, 1.f};
    float metallic = 0.f;
    float roughness = 1.f;
    Vec3 emissive;

    // The share of the surface an alpha cut-out keeps. Rays still land on all
    // of it: a reflection sees the environment through the rest.
    float coverage = 1.f;

    bool operator==(const TraceMaterial&) const = default;
};

// Three float4 records per material: (base colour, metallic), (emissive,
// roughness), (coverage, 0, 0, 0). An empty list gives one default material.
inline constexpr int traceMaterialRecordCount = 3;

Vector<Vec4> traceMaterialRecords(Span<const TraceMaterial> materials);

// The material of a hit's instance (a TraceHit's instance, as a float), the
// last of materialCount for an id past them.
struct ShaderTraceMaterial
{
    GPU::Float3 diffuseColour() const;

    GPU::Float3 baseColour;
    GPU::Float metallic;
    GPU::Float3 emissive;
    GPU::Float roughness;
    GPU::Float coverage;
};

ShaderTraceMaterial traceMaterialAt(const GPU::Uniform<GPU::InputBuffer>& materials,
                                    const GPU::Float& instance,
                                    const GPU::Float& materialCount);

// The environment rays see: a radiance cube with prefiltered mips (level
// roughness * maxLevel holding that roughness's blur), scaled by tint, or
// without one a flat colour (tint) all round.
struct TraceEnvironment
{
    const GPU::Texture* cube = nullptr;
    float maxLevel = 0.f;
    Vec3 tint {1.f, 1.f, 1.f};
};

// Each ray's radiance, one float4 per ray: (radiance, 1) for an active ray,
// zero for an inactive one. A hit is shaded with its material; a miss reads
// the environment along the ray, blurred by the roughness of the surface the
// ray left (its pixel's surface record, samples rays to a pixel). Dispatched
// over the same grid as the rays' kernel.
struct ReflectionShadingKernel final : GPU::ComputeProgram
{
    ReflectionShadingKernel();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor,
                        rays,
                        hits,
                        surfaces,
                        materials,
                        lights,
                        radiance,
                        environment,
                        environmentTint,
                        counts)
    }

    void define() override;

    GPU::Uniform<GPU::InputBuffer> rays;
    GPU::Uniform<GPU::InputBuffer> hits;
    GPU::Uniform<GPU::InputBuffer> surfaces;
    GPU::Uniform<GPU::InputBuffer> materials;
    GPU::Uniform<GPU::InputBuffer> lights;
    GPU::Uniform<GPU::OutputBuffer> radiance;
    GPU::Uniform<GPU::TextureCube> environment;
    // xyz: the tint, w: the cube's highest level.
    GPU::Uniform<GPU::Float4> environmentTint;
    // x: rays to a pixel, y: lights, z: materials (as floats).
    GPU::Uniform<GPU::Float4> counts;
};
} // namespace EACPModels::Blocks
