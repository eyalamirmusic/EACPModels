#pragma once

#include "SceneEffect.h"

namespace EACPModels::Blocks
{
struct WaterfallSheetProgram;
struct WaterfallFoamProgram;

// Lengths are in metres, y is up.
struct WaterfallSettings
{
    // The middle of the lip the water leaves, and the still water's level it
    // falls to.
    Vec3 source {0.f, 2.f, 0.f};
    float landingLevel = 0.f;
    float width = 0.6f;

    // The horizontal, unit way it leaves, and how fast.
    Vec3 direction {0.f, 0.f, 1.f};
    float speed = 0.5f;
    float gravity = 9.8f;

    // How much wider the foot is than the lip, as a share, and how far the
    // middle of the sheet bows out.
    float spread = 0.35f;
    float bow = 0.05f;

    float refraction = 0.05f;
    float whiteness = 1.f;

    // How far the foam reaches over the water, and how fast it spreads.
    float foamReach = 1.7f;
    float foamSpeed = 0.55f;

    // The water it falls into shows it.
    std::optional<EffectMirror> mirror;

    // How long the water is in the air, and where it lands.
    float airtime() const;
    Vec3 landing() const;
};

// Water falling freely from a lip as one torn, refracting sheet, and the foam
// it leaves where it lands. Its spray is waterfallMistParticles' and
// waterfallDropletParticles', at landing().
class Waterfall final : public SceneEffect
{
public:
    explicit Waterfall(const WaterfallSettings& settingsToUse = {});
    ~Waterfall() override;

    const WaterfallSettings& getSettings() const { return settings; }

    // How much water runs, from 0, dry, to 1.
    void setFlow(float flowToUse) { flow = flowToUse; }

    // The share of the sun's light that reaches it, which is not worked out
    // from the shadow maps.
    void setSunlight(float share) { sunlight = share; }

    bool prepare(const GPU::RenderPipelineDescriptor& pipeline) override;
    void draw(GPU::RenderPass& pass, const SceneEffectView& view) override;

    int getNumPipelines() const
    {
        return sheet.getNumPipelines() + foam.getNumPipelines();
    }

private:
    WaterfallSettings settings;
    float flow = 1.f;
    float sunlight = 1.f;
    EffectNoise noise;
    PipelinePrograms<WaterfallSheetProgram> sheet;
    PipelinePrograms<WaterfallFoamProgram> foam;
};
} // namespace EACPModels::Blocks
