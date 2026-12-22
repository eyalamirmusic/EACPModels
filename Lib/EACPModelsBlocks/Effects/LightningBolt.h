#pragma once

#include "SceneEffect.h"

namespace EACPModels::Blocks
{
struct LightningBoltProgram;

// A forked bolt in the sky and the cloud lit around its head. The light it
// throws on the scene is the caller's: a directional light and a brighter
// environment for the frames it lasts.
class LightningBolt final : public SceneEffect
{
public:
    LightningBolt();
    ~LightningBolt() override;

    bool prepare(const GPU::RenderPipelineDescriptor& pipeline) override;
    void draw(GPU::RenderPass& pass, const SceneEffectView& view) override;

    int getNumPipelines() const { return program.getNumPipelines(); }

    // From 0, dark, to 1.
    float brightness = 0.f;

    // The horizontal, unit way to where it strikes, how far off, and how high
    // the picture of it reaches.
    Vec3 toward {0.f, 0.f, -1.f};
    float distance = 160.f;
    float height = 130.f;
    // Its shape.
    float seed = 1.f;

    float boltRadiance = 14.f;
    float cloudRadiance = 0.7f;

private:
    EffectNoise noise;
    PipelinePrograms<LightningBoltProgram> program;
};
} // namespace EACPModels::Blocks
