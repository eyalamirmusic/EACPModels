#pragma once

#include "../Particles/ParticleSystem.h"

#include <optional>

namespace EACPModels::Blocks
{
// The finished scene an effect is drawn over, and what lights it.
struct SceneEffectView
{
    // As particles have it, its sceneDepth from GBufferTargets::getMotion().
    ParticleSystemView lighting;

    // The scene's linear colour, not an attachment of the pass drawn in.
    const GPU::Texture* scene = nullptr;

    float timeSeconds = 0.f;
};

// Something drawn over a finished scene in linear HDR colour, into a pass
// without depth, which it hides itself by: falling water, flames, a bolt of
// lightning.
class SceneEffect
{
public:
    virtual ~SceneEffect() = default;

    // For passes of this format, before the pass opens. False when its
    // program could not be built.
    virtual bool prepare(const GPU::RenderPipelineDescriptor& pipeline) = 0;
    virtual void draw(GPU::RenderPass& pass, const SceneEffectView& view) = 0;
};

// Still water an effect shows in: it is drawn again, upside down, wherever
// the picture shows the water.
struct EffectMirror
{
    float level = 0.f;
    // How far the waves push what is mirrored.
    float roughness = 0.25f;
};

// The pipeline effects blend with: One over OneMinusSourceAlpha, no depth.
GPU::RenderPipelineDescriptor effectPipeline(GPU::RenderPipelineDescriptor pipeline);

// CloudNoise as a texture, made once for a device.
class EffectNoise
{
public:
    // Null without a device.
    const GPU::Texture* get();

private:
    std::optional<GPU::Texture> texture;
};
} // namespace EACPModels::Blocks
