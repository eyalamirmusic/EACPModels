#pragma once

#include "../Program/ComposedProgram.h"

// What the effects of SceneEffect.h read: the camera, the lights, the scene
// behind them and noise. Header and EffectUniforms.cpp only, for the shader
// tool.
namespace EACPModels::Blocks
{
struct SceneEffectView;

inline constexpr auto maxEffectLights = 4;

struct EffectUniforms final
{
    EffectUniforms();

    void visit(GPU::ShaderVisitor& visitor);

    // Everything but the noise, for a target of this size. sunlight is the
    // share of the sun's light that reaches the effect.
    void set(const SceneEffectView& view,
             int width,
             int height,
             float sunlight = 1.f);

    // The uv of the pixel being shaded.
    GPU::Float2 screenUv(const GPU::Float2& pixel) const;

    // The view depth of the scene there.
    GPU::Float sceneDepthAt(const GPU::Float2& uv) const;

    // The scene's point behind a point of the effect, seen from the eye.
    GPU::Float3 sceneBehind(const GPU::Float3& world, const GPU::Float2& uv) const;

    GPU::Float viewDepthOf(const GPU::Float3& world) const;

    // What falls on something white that scatters light all round; ahead, from
    // 0 to 1, is how much brighter it is against the sun.
    GPU::Float3 lightAt(const GPU::Float3& world, float ahead) const;

    // Two octaves of clouds from 0 to 1, a tile to a unit of uv.
    GPU::Float2 noiseAt(const GPU::Float2& uv) const;

    GPU::Uniform<GPU::Float4x4> viewProjection;
    // xyz: the eye; w: the time in seconds.
    GPU::Uniform<GPU::Float4> eye;
    // xyz: the unit axis.
    GPU::Uniform<GPU::Float4> forward;
    // xy: one over the target's size; z: its width over its height.
    GPU::Uniform<GPU::Float4> target;
    // xyz: the way the sun's light travels.
    GPU::Uniform<GPU::Float4> sunTravel;
    GPU::Uniform<GPU::Float4> sunRadiance;
    GPU::Uniform<GPU::Float4> ambient;
    // xyz: the place; w: the range.
    Array<GPU::Uniform<GPU::Float4>, maxEffectLights> lightPlaces;
    Array<GPU::Uniform<GPU::Float4>, maxEffectLights> lightRadiances;

    GPU::Uniform<GPU::Texture2D> sceneImage;
    // The view depth in z, as GBufferTargets::getMotion() keeps it.
    GPU::Uniform<GPU::Texture2D> sceneMotion;
    GPU::Uniform<GPU::Texture2D> noise;
};

// The surface of still water an effect is mirrored in.
struct MirrorUniforms final
{
    void visit(GPU::ShaderVisitor& visitor)
    {
        visitor("blocksEffectMirror", mirror);
    }

    // The point as it is, or its image under the water.
    GPU::Float3 place(const GPU::Float3& world) const;

    struct Reflection
    {
        // How much of the image the water shows: 1 for the effect itself, 0
        // where the picture shows no water.
        GPU::Float share;
        // How far the waves push it, across the picture.
        GPU::Float wobble;
    };

    Reflection reflectionAt(const EffectUniforms& effect,
                            const GPU::Float3& world,
                            const GPU::Float2& uv) const;

    // x: 1 for the image, y: the water's level, z: how rough the water is.
    GPU::Uniform<GPU::Float4> mirror;
};
} // namespace EACPModels::Blocks
