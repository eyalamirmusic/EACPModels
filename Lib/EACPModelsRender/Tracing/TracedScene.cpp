#include "TracedScene.h"

#include <EACPModels/Textures/AverageColour.h>
#include <EACPModels/Threads/Concurrently.h>
#include <EACPModelsBlocks/Trace/TracedLighting.h>

#include <algorithm>

namespace EACPModels::Render
{
namespace
{
// The mean of each image a material's colour, metallic-roughness or emission
// comes from, worked out once however many materials share it.
class TextureAverages
{
public:
    TextureAverages(const Model& modelToUse, const GpuModel& gpuModel)
        : model(modelToUse)
    {
        srgb.resize(model.images.size());
        linear.resize(model.images.size());

        auto srgbUsed = Vector<std::uint8_t> {};
        auto linearUsed = Vector<std::uint8_t> {};
        srgbUsed.resize(model.images.size(), 0);
        linearUsed.resize(model.images.size(), 0);

        auto mark = [&](Vector<std::uint8_t>& used, const GpuTextureSlot& slot)
        {
            if (auto image = imageOf(slot); image >= 0)
                used[image] = 1;
        };

        for (const auto& material: gpuModel.materials)
        {
            mark(srgbUsed, material.baseColour);
            mark(srgbUsed, material.emissive);
            mark(linearUsed, material.metallicRoughness);
        }

        forEachConcurrently(
            model.images.size(),
            [&](int i)
            {
                if (srgbUsed[i] != 0)
                    srgb[i] = averageColourOf(model.images[i], ColourEncoding::Srgb);

                if (linearUsed[i] != 0)
                    linear[i] =
                        averageColourOf(model.images[i], ColourEncoding::Linear);
            });
    }

    AverageColour colourOf(const GpuTextureSlot& slot) const
    {
        return averageIn(srgb, slot);
    }

    AverageColour dataOf(const GpuTextureSlot& slot) const
    {
        return averageIn(linear, slot);
    }

private:
    int imageOf(const GpuTextureSlot& slot) const
    {
        if (slot.texture < 0 || slot.texture >= model.textures.size())
            return -1;

        auto image = model.textures[slot.texture].imageIndex;
        return image < model.images.size() ? image : -1;
    }

    AverageColour averageIn(const Vector<AverageColour>& averages,
                            const GpuTextureSlot& slot) const
    {
        auto image = imageOf(slot);
        return image >= 0 ? averages[image] : AverageColour {};
    }

    const Model& model;
    Vector<AverageColour> srgb;
    Vector<AverageColour> linear;
};

Blocks::TraceMaterial traceMaterialOf(const GpuMaterial& source,
                                      const TextureAverages& averages)
{
    auto colour = averages.colourOf(source.baseColour);
    auto metallicRoughness = averages.dataOf(source.metallicRoughness).all;
    auto shown = source.alphaMode == AlphaMode::Opaque ? colour.all : colour.visible;

    auto material = Blocks::TraceMaterial {};
    material.baseColour = source.baseColourFactor.xyz() * shown;
    material.metallic = source.metallicFactor * metallicRoughness.z;
    material.roughness = source.roughnessFactor * metallicRoughness.y;
    material.emissive =
        source.emissiveFactor * averages.colourOf(source.emissive).all;

    if (source.alphaMode == AlphaMode::Mask)
        material.coverage = std::min(source.baseColourFactor.w * colour.alpha, 1.f);

    return material;
}

Vector<Blocks::TraceMaterial> makeTraceMaterials(const GpuModel& gpuModel,
                                                 const TextureAverages& averages)
{
    auto materials = Vector<Blocks::TraceMaterial> {};

    for (const auto& material: gpuModel.materials)
        materials.add(traceMaterialOf(material, averages));

    return materials;
}

// Seen in traced reflections, but casting no traced shadow or occlusion.
bool letsLightThrough(const GpuModel& model, int materialIndex)
{
    return materialIndex >= 0 && materialIndex < model.materials.size()
           && model.materials[materialIndex].letsLightThrough();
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

    auto averages = TextureAverages {model, gpuModel};
    auto materials = makeTraceMaterials(gpuModel, averages);

    for (const auto& material: gpuModel.materials)
        geometry.emissiveAverages.add(averages.colourOf(material.emissive).all);

    auto place = [&](const TracePlacement& placement, int meshIndex, int material)
    {
        auto hasMaterial = material >= 0 && material < materials.size();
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
        geometry.materials.add(hasMaterial ? materials[material]
                                           : Blocks::TraceMaterial {});
        geometry.sourceMaterials.add(hasMaterial ? material : -1);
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

void PosedTraceInstances::reset(const GpuModel& model)
{
    const auto& geometry = model.traceGeometry;
    instances = geometry.scene.instances;
    nodeWorlds.clear();
    firstOf.clear();

    for (const auto& drawInstance: model.instances)
        nodeWorlds.add(drawInstance.worldMatrix);

    // makeTraceGeometry places the draw instances in their order.
    for (int i = 0; i < geometry.placements.size(); ++i)
        while (firstOf.size() <= geometry.placements[i].drawInstance)
            firstOf.add(i);

    firstOf.resize(model.instances.size() + 1, geometry.placements.size());
}

bool PosedTraceInstances::pose(const GpuModel& model,
                               const ModelDeformation& deformation)
{
    auto moved = false;

    for (int node = 0; node < nodeWorlds.size(); ++node)
    {
        const auto& drawInstance = model.instances[node];
        const auto* animated = deformation.nodeWorldMatrix(drawInstance.nodeIndex);
        const auto& world =
            animated != nullptr ? *animated : drawInstance.worldMatrix;

        if (world == nodeWorlds[node])
            continue;

        nodeWorlds[node] = world;

        for (int i = firstOf[node]; i < firstOf[node + 1]; ++i)
        {
            const auto& placement = model.traceGeometry.placements[i];
            instances[i].transform = placedMatrix(model, placement, world);
            moved = true;
        }
    }

    return moved;
}
} // namespace EACPModels::Render
