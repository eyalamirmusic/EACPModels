#pragma once

#include "SceneEffect.h"

namespace EACPModels::Blocks
{
struct FlameProgram;

// A fire standing on its foot, in world units.
struct Flame
{
    Vec3 foot;
    float halfWidth = 0.5f;
    float height = 1.2f;
    // What sets it apart from other fires.
    float seed = 0.f;
    // How strongly it burns, from 0, out, to 1.
    float strength = 1.f;
};

// How bright a fire burns from moment to moment, around 1: for the light it
// gives. The same for the same seconds and seed.
float flameFlicker(float seconds, float seed);

// Procedural flames, each a few sheets of fire turned to the eye. Their light
// on the scene is the caller's: a point light, scaled by flameFlicker.
class Flames final : public SceneEffect
{
public:
    Flames();
    ~Flames() override;

    bool prepare(const GPU::RenderPipelineDescriptor& pipeline) override;
    void draw(GPU::RenderPass& pass, const SceneEffectView& view) override;

    int getNumPipelines() const { return program.getNumPipelines(); }

    Vector<Flame> fires;

    // The radiance of a flame's core.
    float radiance = 2.6f;
    // Along x, how far it bends the flames' tips.
    float wind = 0.f;
    // Still water that shows them.
    std::optional<EffectMirror> mirror;

private:
    void drawFires(GPU::RenderPass& pass, const Vec3& eye);

    EffectNoise noise;
    PipelinePrograms<FlameProgram> program;
};
} // namespace EACPModels::Blocks
