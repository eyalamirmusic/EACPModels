#include "SkyRenderer.h"
#include "SkyShader.h"

#include <algorithm>
#include <utility>

namespace EACPModels::Render
{
SkyRenderer::SkyRenderer() = default;
SkyRenderer::~SkyRenderer() = default;
SkyRenderer::SkyRenderer(SkyRenderer&&) noexcept = default;
SkyRenderer& SkyRenderer::operator=(SkyRenderer&&) noexcept = default;

Mat4 SkyRenderer::inverseSkyViewProjection(const Mat4& view, const Mat4& projection)
{
    auto rotationOnly = view;
    rotationOnly.setColumn(3, {0.f, 0.f, 0.f, 1.f});
    return (projection * rotationOnly).inverted();
}

GPU::RenderPipelineDescriptor SkyPipelineKey::descriptor() const
{
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = colorFormat;
    descriptor.sampleCount = sampleCount;
    descriptor.depth = depth;
    descriptor.depthWrite = false;
    descriptor.depthCompare =
        reversedZ ? GPU::DepthCompare::GreaterEqual : GPU::DepthCompare::LessEqual;
    return descriptor;
}

SkyShader& SkyRenderer::shaderFor(const SkyPipelineKey& key)
{
    for (auto& entry: pipelines)
        if (entry.key == key)
            return *entry.shader;

    auto shader = makeOwned<SkyShader>();
    shader->setVertices(fullscreenTriangle);
    shader->prepare(key.descriptor());

    auto* pointer = shader.get();
    pipelines.add(PipelineEntry {key, std::move(shader)});
    return *pointer;
}

void SkyRenderer::draw(GPU::RenderPass& pass,
                       const EnvironmentLighting& environment,
                       const Mat4& view,
                       const Mat4& projection,
                       const SkyOptions& options)
{
    if (!environment.isValid() || !environment.isBaked())
        return;

    auto key = SkyPipelineKey {
        options.colorFormat, options.sampleCount, options.depth, options.reversedZ};
    auto& shader = shaderFor(key);
    auto blur = std::clamp(options.blur, 0.f, 1.f);
    auto blurred = blur > 0.f;

    shader.environment =
        blurred ? environment.specularCube() : environment.environmentCube();
    shader.environmentSampler = environment.cubeSampler();
    shader.inverseViewProjection = inverseSkyViewProjection(view, projection);
    shader.mipLevel = blurred ? blur * environment.specularMaxLevel() : 0.f;
    shader.intensity = options.intensity;
    shader.farDepth = options.reversedZ ? 0.f : 1.f;
    shader.resolveWeight = std::max(options.resolveWeight, 0.f);
    shader.haze.set(options.fog);
    shader.eyePosition = options.eye;

    pass.draw(shader);
}
} // namespace EACPModels::Render
