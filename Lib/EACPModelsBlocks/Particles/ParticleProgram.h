#pragma once

#include "../Program/ComposedProgram.h"
#include "../Shadows/CascadedShadowReceiver.h"
#include "../Shelter/ShelterSampling.h"
#include "ParticleRandom.h"

// Header and define() only, for the shader tool.
namespace EACPModels::Blocks
{
struct ParticleSystemCorner final
{
    Vec2 position;
};

inline constexpr auto maxParticleSystemLights = 4;

// Draws an emitter's particles as instanced quads read from its kernel's
// records, in linear HDR colour with premultiplied alpha: blend One with
// OneMinusSourceAlpha.
struct ParticleProgram final : ComposedProgram
{
    ParticleProgram();

    void define() override;
    void reflectMembers(GPU::ShaderVisitor& visitor) override;

    void setSettings(const ParticleSettings& settings, int capacity);

    GPU::Uniform<GPU::InputBuffer> records;
    GPU::Uniform<GPU::UInt> firstSerial;
    GPU::Uniform<GPU::UInt> capacity;
    GPU::Uniform<GPU::UInt> seed;
    GPU::Uniform<GPU::UInt> shape;
    // 1 where the records hold what the caller supplied at birth.
    GPU::Uniform<GPU::UInt> hasSupplied;
    GPU::Uniform<GPU::UInt> recordStride;

    GPU::Uniform<GPU::Float4x4> viewProjection;
    // xyz: the eye; w: the time since the last step.
    GPU::Uniform<GPU::Float4> eye;
    // xyz: the unit axis; w: a pixel's size at a view depth of 1.
    GPU::Uniform<GPU::Float4> forward;
    // xyz: the unit axis; w: one over the target's width, and its height.
    GPU::Uniform<GPU::Float4> right;
    GPU::Uniform<GPU::Float4> up;

    // xyz: the way the sun's light travels.
    GPU::Uniform<GPU::Float4> sunTravel;
    GPU::Uniform<GPU::Float4> sunRadiance;
    GPU::Uniform<GPU::Float4> ambient;

    // xyz: the half extent it wraps within around followCentre; w: 1 to wrap.
    GPU::Uniform<GPU::Float4> followExtent;
    GPU::Uniform<GPU::Float4> followCentre;
    // x: the floor's height, y: 1 where there is one, z: the spin, w: the
    // seconds a streak is long.
    GPU::Uniform<GPU::Float4> motion;
    // x: at birth, y: at death, z: its variation, w: the brightness's.
    GPU::Uniform<GPU::Float4> size;
    GPU::Uniform<GPU::Float4> colourAtBirth;
    GPU::Uniform<GPU::Float4> colourAtDeath;
    // x: the colour over life, y: fade in, z: fade out, w: near fade.
    GPU::Uniform<GPU::Float4> life;
    // x: emission, y: lighting, z: blink rate, w: blink depth.
    GPU::Uniform<GPU::Float4> glow;
    // x: the soft distance, y: additive, z: the forward scattering, w: the
    // height scale.
    GPU::Uniform<GPU::Float4> blending;
    // x: the raggedness, y: the stretch in seconds, z: the shadowing.
    GPU::Uniform<GPU::Float4> wisp;

    GPU::Uniform<GPU::Texture2D> noise;
    GPU::Uniform<GPU::Texture2D> viewDepth;
    GPU::Uniform<GPU::TextureDepth2D> depthBuffer;
    // The channel of viewDepth that holds the depth.
    GPU::Uniform<GPU::Float4> viewDepthChannel;
    // x: 1 to read viewDepth, 2 to read depthBuffer, 0 for neither. yz: view
    // depth is z / (y + stored depth).
    GPU::Uniform<GPU::Float4> depthSource;

    // What hides a particle that is under it; crowns stand on it already.
    ShelterUniforms shelter;
    GPU::Uniform<GPU::InputBuffer> shelterHeights;

    CascadedShadowReceiverUniforms sunShadow;

    // xyz: the place; w: the range.
    Array<GPU::Uniform<GPU::Float4>, maxParticleSystemLights> lightPlaces;
    Array<GPU::Uniform<GPU::Float4>, maxParticleSystemLights> lightRadiances;

private:
    struct Axes
    {
        GPU::Float3 x;
        GPU::Float3 y;
        GPU::Float3 centre;
        GPU::Float3 normal;
    };

    struct Look
    {
        GPU::Float2 corner;
        // Age over lifetime, a random number, and how far behind it the
        // scene is.
        GPU::Float age;
        GPU::Float random;
        GPU::Float clearance;
        // A pixel's size, in the units of corner, and the angle it has spun.
        GPU::Float pixel;
        GPU::Float turn;
    };

    GPU::Bool isShape(ParticleShape wanted);
    GPU::Float3 lightAt(const GPU::Float3& place,
                        const GPU::Float3& toEye,
                        const GPU::Float3& normal,
                        const GPU::Float& sunShare);
    // The share of the sun that reaches the part of a particle at `offset`
    // from its centre. Vertex stage only.
    GPU::Float sunShareAt(const GPU::Float3& centre,
                          const GPU::Float3& offset,
                          const GPU::Float& size,
                          const GPU::Bool& isDrawn);
    GPU::Float blinkOf(const GPU::UInt& serial, const GPU::Float& seconds);
    GPU::Float sceneDepthAt(const GPU::Float2& pixel);
    // x: the opacity, y: what the colour is multiplied by.
    GPU::Float2 profileOf(const Look& look);
    GPU::Float2 turnedCorner(const Look& look);
    GPU::Float2 puffProfile(const Look& look);
    GPU::Float2 raggedPuffProfile(const Look& look);
    GPU::Float2 crownProfile(const Look& look);
    GPU::Float2 leafProfile(const Look& look);
};
} // namespace EACPModels::Blocks
