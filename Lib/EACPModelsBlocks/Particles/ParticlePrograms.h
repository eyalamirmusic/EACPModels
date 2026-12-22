#pragma once

#include "../Program/ComposedProgram.h"
#include "../Shadows/CascadedShadowReceiver.h"
#include "ParticleField.h"

// The two programs Particles draws with, one per ParticleStyle: an instance
// per particle, a camera-facing quad placed by ParticleMotion in the vertex
// shader, added to the target with alpha left alone.
namespace EACPModels::Blocks
{
struct ParticleCornerVertex final
{
    Vec2 position;
};

inline constexpr ParticleCornerVertex particleCorners[6] = {{{-1.f, -1.f}},
                                                            {{1.f, -1.f}},
                                                            {{1.f, 1.f}},
                                                            {{-1.f, -1.f}},
                                                            {{1.f, 1.f}},
                                                            {{-1.f, 1.f}}};

struct ParticleFieldUniforms final
{
    void visit(GPU::ShaderVisitor& visitor);
    void set(const PackedParticleField& field);

    // PackedParticleField's, member by member.
    GPU::Uniform<GPU::Float4> centre;
    GPU::Uniform<GPU::Float4> reach;
    GPU::Uniform<GPU::Float4> drift;
    GPU::Uniform<GPU::Float4> wander;
    GPU::Uniform<GPU::Float4> shape;
    GPU::Uniform<GPU::Float4> colour;
    GPU::Uniform<GPU::Float4> fades;
    GPU::Uniform<GPU::UInt> seed;
};

struct ParticleViewUniforms final
{
    ParticleViewUniforms();

    void visit(GPU::ShaderVisitor& visitor);

    GPU::Uniform<GPU::Float4x4> view;
    GPU::Uniform<GPU::Float4x4> projection;
    // xy: a texel of the target in uv, z: a pixel's world size per unit of
    // view depth, w: 1 to read sceneDepth.
    GPU::Uniform<GPU::Float4> target;
    // DepthOfFieldProgram's: circleOfConfusionScale, the focus distance and
    // the widest radius in pixels, which is 0 without a lens.
    GPU::Uniform<GPU::Float4> lens;
    // The view depth in z, as a G-buffer's motion target.
    GPU::Uniform<GPU::Texture2D> sceneDepth;
};

struct EmissiveParticleProgram final : ComposedProgram
{
    EmissiveParticleProgram();

    void reflectMembers(GPU::ShaderVisitor& visitor) override
    {
        field.visit(visitor);
        view.visit(visitor);
    }

    void define() override;

    ParticleFieldUniforms field;
    ParticleViewUniforms view;
};

struct LitParticleProgram final : ComposedProgram
{
    LitParticleProgram();

    void reflectMembers(GPU::ShaderVisitor& visitor) override;

    void define() override;

    ParticleFieldUniforms field;
    ParticleViewUniforms view;

    CascadedShadowReceiverUniforms sunShadow;
    // xyz: the way the sun's light travels; w: 1 to read its cascades.
    GPU::Uniform<GPU::Float4> sunLight;
    GPU::Uniform<GPU::Float4> sunRadiance;
    GPU::Uniform<GPU::Float4> ambient;
    GPU::Uniform<GPU::Float4> eye;
    // A light a matrix, by column: its position and range (0 unlimited); its
    // radiance; the way it points; its cone's scale and offset. Black where
    // unused.
    Array<GPU::Uniform<GPU::Float4x4>, maxParticleLights> lights;
};
} // namespace EACPModels::Blocks
