#pragma once

#include "EffectUniforms.h"

// The programs of Waterfall, Flames and LightningBolt. Header and define()
// only, for the shader tool.
namespace EACPModels::Blocks
{
struct EffectCornerVertex final
{
    // x from -1 to 1 across, y from 0 to 1 along.
    Vec2 position;
};

// The sheet falling freely from a lip: a grid whose y is the share of the
// time the water is in the air.
struct WaterfallSheetProgram final : ComposedProgram
{
    WaterfallSheetProgram() { compile(); }

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        effect.visit(visitor);
        reflection.visit(visitor);
        EACP_GPU_FIELDS(visitor, source, flowDirection, shape, look)
    }

    EffectUniforms effect;
    MirrorUniforms reflection;

    // xyz: the middle of the lip; w: half its width.
    GPU::Uniform<GPU::Float4> source;
    // xyz: the horizontal way the water leaves; w: how fast.
    GPU::Uniform<GPU::Float4> flowDirection;
    // x: the seconds in the air, y: gravity, z: how much wider the foot is,
    // w: how far the sheet bows out.
    GPU::Uniform<GPU::Float4> shape;
    // x: the flow from 0 to 1, y: the refraction, z: the whiteness.
    GPU::Uniform<GPU::Float4> look;
};

// The foam that spreads over the water where the sheet lands.
struct WaterfallFoamProgram final : ComposedProgram
{
    WaterfallFoamProgram() { compile(); }

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        effect.visit(visitor);
        EACP_GPU_FIELDS(visitor, landing, look)
    }

    EffectUniforms effect;

    // xyz: where the water lands; w: how far the foam reaches.
    GPU::Uniform<GPU::Float4> landing;
    // x: the flow, y: half the sheet's width, z: how fast the foam spreads.
    GPU::Uniform<GPU::Float4> look;
};

struct FlameProgram final : ComposedProgram
{
    FlameProgram() { compile(); }

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        effect.visit(visitor);
        reflection.visit(visitor);
        EACP_GPU_FIELDS(visitor, base, shape, look)
    }

    EffectUniforms effect;
    MirrorUniforms reflection;

    // xyz: the middle of the flame's foot; w: how strongly it burns, 0 to 1.
    GPU::Uniform<GPU::Float4> base;
    // x: half the width, y: the height, z: what sets it apart from others,
    // w: how far the wind bends its tip along x.
    GPU::Uniform<GPU::Float4> shape;
    // x: the radiance of its core.
    GPU::Uniform<GPU::Float4> look;
};

// A bolt and the cloud it lights, on an upright quad far away.
struct LightningBoltProgram final : ComposedProgram
{
    LightningBoltProgram() { compile(); }

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        effect.visit(visitor);
        EACP_GPU_FIELDS(visitor, foot, right, look)
    }

    EffectUniforms effect;

    // xyz: the middle of the quad's lower edge; w: its height.
    GPU::Uniform<GPU::Float4> foot;
    // xyz: the unit way across it; w: half its width.
    GPU::Uniform<GPU::Float4> right;
    // x: the radiance of the bolt, y: the cloud's glow, z: the bolt's seed.
    GPU::Uniform<GPU::Float4> look;

private:
    GPU::Float sideways(const GPU::Float& height, const GPU::Float& seed);
};
} // namespace EACPModels::Blocks
