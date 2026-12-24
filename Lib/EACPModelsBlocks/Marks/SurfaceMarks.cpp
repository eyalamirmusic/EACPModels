#include "SurfaceMarks.h"

#include <algorithm>
#include <utility>

namespace EACPModels::Blocks
{
SurfaceMarks::SurfaceMarks(SurfaceMarkMesh meshToUse,
                           const SurfaceMarkSettings& settingsToUse)
    : mesh(std::move(meshToUse))
    , currentSettings(settingsToUse)
{
}

bool SurfaceMarks::prepare(GPU::RenderPipelineDescriptor pipeline)
{
    if (mesh.indices.empty() || !GPU::Device::shared().isValid())
        return false;

    pipeline.blend = GPU::BlendState {};
    pipeline.blend->enabled = true;
    pipeline.blend->sourceColor = GPU::BlendFactor::One;
    pipeline.blend->destinationColor = GPU::BlendFactor::OneMinusSourceAlpha;
    pipeline.blend->sourceAlpha = GPU::BlendFactor::One;
    pipeline.blend->destinationAlpha = GPU::BlendFactor::OneMinusSourceAlpha;
    pipeline.depthWrite = false;
    pipeline.cullMode = GPU::CullMode::None;
    pipeline.topology = GPU::PrimitiveTopology::Triangles;
    return program.prepare(pipeline,
                           [&](SurfaceMarkProgram& made)
                           {
                               made.setVertices(mesh.vertices);
                               made.setIndices(mesh.indices.data(),
                                               mesh.indices.size());
                           });
}

void SurfaceMarks::draw(GPU::RenderPass& pass,
                        const Mat4& viewProjection,
                        const Vec3& eye)
{
    if (!program.isReady())
        return;

    const auto& s = currentSettings;
    auto loops = s.loopSeconds > 0.f;
    auto& shader = *program;
    shader.viewProjection = viewProjection;
    shader.eye = Vec4 {eye.x, eye.y, eye.z, s.pull};
    shader.ageing = Vec4 {static_cast<float>(seconds),
                          loops ? 1.f / s.loopSeconds : 0.f,
                          s.holdSeconds,
                          std::max(s.lifeSeconds, s.holdSeconds + 1e-3f)};
    shader.look = Vec4 {s.darkness,
                        std::clamp(s.feather, 1e-3f, 1.f),
                        s.grain,
                        loops ? s.loopSeconds : 0.f};
    pass.draw(shader);
}
} // namespace EACPModels::Blocks
