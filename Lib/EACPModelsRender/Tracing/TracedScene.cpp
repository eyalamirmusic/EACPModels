#include "TracedScene.h"

#include <EACPModelsBlocks/Trace/TracedLighting.h>

namespace EACPModels::Render
{
namespace
{
Blocks::TraceMaterial traceMaterialOf(const GpuModel& model, int materialIndex)
{
    auto material = Blocks::TraceMaterial {};

    if (materialIndex < 0 || materialIndex >= model.materials.size())
        return material;

    const auto& source = model.materials[materialIndex];
    const auto& base = source.baseColourFactor;
    material.baseColour = {base.x, base.y, base.z};
    material.metallic = source.metallicFactor;
    material.roughness = source.roughnessFactor;
    material.emissive = source.emissiveFactor;
    return material;
}

// Glass (transmission) and blended surfaces: seen in traced reflections, but
// casting no traced shadow or occlusion, since light passes through them.
bool letsLightThrough(const GpuModel& model, int materialIndex)
{
    if (materialIndex < 0 || materialIndex >= model.materials.size())
        return false;

    const auto& material = model.materials[materialIndex];
    return material.extensions.hasTransmission()
           || material.alphaMode == AlphaMode::Blend;
}

Blocks::TraceMesh traceMeshOf(const Primitive& primitive)
{
    auto mesh = Blocks::TraceMesh {};

    if (primitive.topology != Topology::Triangles)
        return mesh;

    for (const auto& vertex: primitive.vertices)
        mesh.positions.add(vertex.position);

    if (primitive.indices.empty())
    {
        auto count = primitive.vertices.size() / 3 * 3;

        for (int i = 0; i < count; ++i)
            mesh.indices.add(static_cast<std::uint32_t>(i));
    }
    else
    {
        auto count = primitive.indices.size() / 3 * 3;

        for (int i = 0; i < count; ++i)
            mesh.indices.add(primitive.indices[i]);
    }

    return mesh;
}

Mat4 placedMatrix(const GpuModel& model,
                  const TracePlacement& placement,
                  const Mat4& nodeWorld)
{
    const auto& instance = model.instances[placement.drawInstance];

    if (placement.batch < 0)
        return nodeWorld;

    return nodeWorld
           * instance.instanceBatches[placement.batch].matrices[placement.matrix];
}
} // namespace

TraceGeometry makeTraceGeometry(const Model& model, const GpuModel& gpuModel)
{
    auto geometry = TraceGeometry {};

    // One trace mesh per primitive, indexed by its mesh's first.
    auto firstMesh = Vector<int> {};

    for (const auto& mesh: model.meshes)
    {
        firstMesh.add(geometry.scene.meshes.size());

        for (const auto& primitive: mesh.primitives)
            geometry.scene.meshes.add(traceMeshOf(primitive));
    }

    auto place = [&](const TracePlacement& placement, int meshIndex, int material)
    {
        auto instance = Blocks::TraceInstance {};
        instance.mesh = meshIndex;
        instance.mask = letsLightThrough(gpuModel, material)
                            ? 0xffu & ~Blocks::tracedOccluderMask
                            : 0xffu;
        instance.id = static_cast<std::uint32_t>(geometry.placements.size());
        instance.transform =
            placedMatrix(gpuModel,
                         placement,
                         gpuModel.instances[placement.drawInstance].worldMatrix);
        geometry.scene.instances.add(instance);
        geometry.placements.add(placement);
        geometry.materials.add(traceMaterialOf(gpuModel, material));
    };

    for (int i = 0; i < gpuModel.instances.size(); ++i)
    {
        const auto& instance = gpuModel.instances[i];

        if (instance.meshIndex < 0 || instance.meshIndex >= model.meshes.size())
            continue;

        const auto& mesh = model.meshes[instance.meshIndex];

        for (int p = 0; p < mesh.primitives.size(); ++p)
        {
            auto meshIndex = firstMesh[instance.meshIndex] + p;

            if (geometry.scene.meshes[meshIndex].triangleCount() == 0)
                continue;

            auto material = mesh.primitives[p].materialIndex;

            if (!instance.isInstanced())
            {
                place({i, p, -1, -1}, meshIndex, material);
                continue;
            }

            for (int b = 0; b < instance.instanceBatches.size(); ++b)
                for (int m = 0; m < instance.instanceBatches[b].matrices.size(); ++m)
                    place({i, p, b, m}, meshIndex, material);
        }
    }

    return geometry;
}

Vector<Blocks::TraceInstance>
    posedTraceInstances(const GpuModel& model, const ModelDeformation& deformation)
{
    auto instances = model.traceGeometry.scene.instances;

    for (int i = 0; i < instances.size(); ++i)
    {
        const auto& placement = model.traceGeometry.placements[i];
        const auto& drawInstance = model.instances[placement.drawInstance];
        const auto* animated = deformation.nodeWorldMatrix(drawInstance.nodeIndex);
        auto nodeWorld = animated != nullptr ? *animated : drawInstance.worldMatrix;
        instances[i].transform = placedMatrix(model, placement, nodeWorld);
    }

    return instances;
}
} // namespace EACPModels::Render
