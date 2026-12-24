#pragma once

#include "IblShaders.h"

#include <EACPModels/Lighting/Directions.h>

#include <algorithm>
#include <span>
#include <string_view>

// The targets and passes image-based lighting is baked with, shared by
// EnvironmentLighting (one map, baked once), CubePrefilter (any cube) and
// AtmosphereLighting (a sky baked again and again).
namespace EACPModels::Render::IblPasses
{
namespace GPU = eacp::GPU;

inline GPU::TextureDescriptor cubeTarget(int size, int levels)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size;
    descriptor.height = size;
    descriptor.format = GPU::TextureFormat::RGBA16Float;
    descriptor.kind = GPU::TextureType::Cube;
    descriptor.renderTarget = true;
    descriptor.mipLevels = levels;
    return descriptor;
}

inline GPU::TextureDescriptor brdfTableTarget(int size)
{
    auto descriptor = GPU::TextureDescriptor {};
    descriptor.width = size;
    descriptor.height = size;
    descriptor.format = GPU::TextureFormat::RG16Float;
    descriptor.renderTarget = true;
    return descriptor;
}

inline GPU::SamplerDescriptor linearClamped(GPU::SamplerMipFilter mipFilter)
{
    auto descriptor = GPU::SamplerDescriptor {};
    descriptor.minFilter = GPU::SamplerFilter::Linear;
    descriptor.magFilter = GPU::SamplerFilter::Linear;
    descriptor.mipFilter = mipFilter;
    return descriptor;
}

template <typename Shader>
void setFace(Shader& shader, int face)
{
    auto basis = cubeFaceBasis(face);
    shader.faceForward = basis.forward;
    shader.faceRight = basis.right;
    shader.faceDown = basis.down;
}

template <typename Shader>
OwningPointer<Shader> preparedFor(GPU::TextureFormat format)
{
    auto shader = makeOwned<Shader>();
    shader->setVertices(fullscreenTriangle);

    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.colorFormat = GPU::pixelFormatFor(format);
    shader->prepare(descriptor);
    return shader;
}

inline GPU::RenderPass beginFacePass(GPU::Frame& frame,
                                     const GPU::Texture& cube,
                                     int level,
                                     int face,
                                     std::string_view label = {})
{
    auto target = GPU::ColorTarget {&cube};
    target.level = level;
    target.slice = face;

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = label;
    return frame.beginMultiTargetPass(std::span {&target, 1}, descriptor);
}

inline void setPrefilterSource(PrefilterShader& shader,
                               const GPU::Texture& environment,
                               const GPU::Sampler& sampler)
{
    shader.environment = environment;
    shader.environmentSampler = sampler;
    shader.sourceFaceSize = static_cast<float>(environment.width());
    shader.sourceMaxLevel = static_cast<float>(environment.mipLevels() - 1);
}

// One face of one level of the GGX-prefiltered cube, from the shader's
// source: level m holds perceptual roughness m / (levels - 1).
inline void drawPrefilteredFace(GPU::Frame& frame,
                                PrefilterShader& shader,
                                const GPU::Texture& specular,
                                int level,
                                int face,
                                int samplesPerTexel,
                                std::string_view label = {})
{
    auto levels = specular.mipLevels();
    auto samples = level == 0 ? 1 : std::max(samplesPerTexel, 1);

    shader.faceSize = static_cast<float>(GPU::mipExtent(specular.width(), level));
    shader.roughness = levels > 1 ? static_cast<float>(level) / (levels - 1) : 0.f;
    shader.sampleCount = static_cast<std::uint32_t>(samples);
    setFace(shader, face);

    auto pass = beginFacePass(frame, specular, level, face, label);
    pass.draw(shader);
}

inline void drawBrdfTable(GPU::Frame& frame,
                          BrdfLutShader& shader,
                          const GPU::Texture& table,
                          int samplesPerTexel)
{
    shader.lutSize = static_cast<float>(table.width());
    shader.sampleCount = static_cast<std::uint32_t>(std::max(samplesPerTexel, 1));

    auto pass = frame.beginPass(table);
    pass.draw(shader);
}
} // namespace EACPModels::Render::IblPasses
