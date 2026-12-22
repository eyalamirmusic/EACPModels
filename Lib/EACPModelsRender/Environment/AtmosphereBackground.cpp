#include "AtmosphereBackground.h"
#include "AtmosphereBackgroundShaders.h"

#include <EACPModelsBlocks/GBuffer/GBufferTargets.h>

#include <algorithm>
#include <utility>

namespace EACPModels::Render
{
AtmosphereBackground::AtmosphereBackground() = default;
AtmosphereBackground::~AtmosphereBackground() = default;
AtmosphereBackground::AtmosphereBackground(AtmosphereBackground&&) noexcept =
    default;
AtmosphereBackground&
    AtmosphereBackground::operator=(AtmosphereBackground&&) noexcept = default;

AtmosphereBackgroundShader&
    AtmosphereBackground::shaderFor(const SkyPipelineKey& key)
{
    for (auto& entry: pipelines)
        if (entry.key == key)
            return *entry.shader;

    auto shader = makeOwned<AtmosphereBackgroundShader>();
    shader->setVertices(fullscreenTriangle);
    shader->prepare(key.descriptor());

    auto* pointer = shader.get();
    pipelines.add(PipelineEntry {key, std::move(shader)});
    return *pointer;
}

void AtmosphereBackground::draw(GPU::RenderPass& pass,
                                const AtmosphereLighting& lighting,
                                const Mat4& view,
                                const Mat4& projection,
                                const SkyOptions& options)
{
    if (!lighting.isValid())
        return;

    auto& shader = shaderFor({options.colorFormat,
                              options.sampleCount,
                              options.depth,
                              options.reversedZ});
    shader.atmosphere.set(lighting.atmosphere(), lighting.atmosphereTextures());
    shader.inverseViewProjection =
        SkyRenderer::inverseSkyViewProjection(view, projection);
    shader.parameters = Vec4 {options.intensity,
                              options.reversedZ ? 0.f : 1.f,
                              std::max(options.resolveWeight, 0.f),
                              0.f};
    shader.haze.set(options.fog);
    shader.eyePosition = options.eye;

    pass.draw(shader);
}

void AtmosphereBackground::drawMotion(GPU::RenderPass& pass, const SkyMotion& motion)
{
    if (!motionShader)
    {
        auto descriptor = Blocks::GBufferTargets::makePipeline();
        descriptor.depthWrite = false;

        motionShader = makeOwned<SkyMotionShader>();
        motionShader->setVertices(fullscreenTriangle);
        motionShader->prepare(descriptor);
    }

    motionShader->inverseViewProjection = SkyRenderer::inverseSkyViewProjection(
        motion.view, motion.jitteredProjection);
    motionShader->currentViewProjection = motion.currentViewProjection;
    motionShader->previousViewProjection = motion.previousViewProjection;
    pass.draw(*motionShader);
}
} // namespace EACPModels::Render
