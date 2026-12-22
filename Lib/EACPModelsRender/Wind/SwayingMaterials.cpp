#include "SwayingMaterials.h"

#include <EACPModelsBlocks/Trace/TracedLighting.h>

#include <algorithm>

namespace EACPModels::Render
{
namespace
{
const GpuMaterial* materialOf(const GpuModel& model, const TracePlacement& placement)
{
    const auto& instance = model.instances[placement.drawInstance];
    auto index = model.meshes[instance.meshIndex]
                     .primitives[placement.primitive]
                     .materialIndex;
    return index >= 0 && index < model.materials.size() ? &model.materials[index]
                                                        : nullptr;
}
} // namespace

void letSway(GpuModel& gpuModel,
             const Model& model,
             std::initializer_list<std::string_view> materialNames)
{
    auto count = std::min(model.materials.size(), gpuModel.materials.size());

    for (int i = 0; i < count; ++i)
        if (std::find(
                materialNames.begin(), materialNames.end(), model.materials[i].name)
            != materialNames.end())
            gpuModel.materials[i].sways = true;

    auto& traced = gpuModel.traceGeometry;

    for (int i = 0; i < traced.placements.size(); ++i)
    {
        const auto* material = materialOf(gpuModel, traced.placements[i]);

        if (material == nullptr || !material->sways)
            continue;

        traced.scene.instances[i].mask &= ~Blocks::tracedOccluderMask;
        traced.shadowMapsHoldMore = true;
    }
}
} // namespace EACPModels::Render
