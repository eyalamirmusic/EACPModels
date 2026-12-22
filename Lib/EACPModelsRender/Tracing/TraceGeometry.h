#pragma once

#include <EACPModelsBlocks/Trace/HitShading.h>
#include <EACPModelsBlocks/Trace/TraceTypes.h>

namespace EACPModels::Render
{
// Where a trace instance sits in a GpuModel: the draw instance, and for an
// instanced node the batch and the matrix within it (-1 for a plain draw).
struct TracePlacement
{
    int drawInstance = -1;
    int primitive = -1;
    int batch = -1;
    int matrix = -1;
};

// What a model's ray-traced lighting runs over: one trace mesh per triangle
// primitive, in its rest pose (skinning and morphs are not followed), and one
// trace instance per drawn primitive (per instance of an instanced node),
// whose id is its index in materials, sourceMaterials and placements. The
// materials already hold their textures' averages; a caller may change them
// from frame to frame (setEmissiveFactor), and the renderer uploads what
// changed.
struct TraceGeometry
{
    Blocks::TraceScene scene;
    Vector<Blocks::TraceMaterial> materials;
    // The GpuModel material each was made from, or -1.
    Vector<int> sourceMaterials;
    Vector<TracePlacement> placements;

    // Each GpuModel material's mean emissive texture, linear.
    Vector<Vec3> emissiveAverages;

    // Some of what casts a shadow stops no traced ray (letSway): the shadow
    // maps then join the traced shadows instead of giving way to them.
    bool shadowMapsHoldMore = false;

    bool empty() const { return scene.instances.empty(); }
};
} // namespace EACPModels::Render
