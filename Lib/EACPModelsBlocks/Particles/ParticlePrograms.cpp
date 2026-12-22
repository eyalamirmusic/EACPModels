#include "ParticlePrograms.h"

#include "../Focus/FocusMaths.h"
#include "../Volumetrics/LightShaftPrograms.h"
#include "ParticleDefocus.h"
#include "ParticleMotion.h"

#include <array>

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
// A sprite thinner than this shimmers as it crosses pixels: it is drawn this
// big and as much dimmer. The emissive one's core is a third of its sprite.
constexpr auto minEmissivePixelRadius = 3.f;
constexpr auto minLitPixelRadius = 1.25f;

// The share of each one's radius that holds most of its light.
constexpr auto emissiveCore = 1.f / 3.f;
constexpr auto litCore = 0.6f;

// How near a light brightens a mote before its falloff is held.
constexpr auto nearestLitDistanceSquared = 0.04f;

constexpr auto lightNames =
    std::array<const char*, maxParticleLights> {"blocksParticleLight0",
                                                "blocksParticleLight1",
                                                "blocksParticleLight2",
                                                "blocksParticleLight3",
                                                "blocksParticleLight4",
                                                "blocksParticleLight5",
                                                "blocksParticleLight6",
                                                "blocksParticleLight7"};

struct PlacedParticle
{
    Float2 corner;
    Float3 centre;
    Float brightness;
    Float viewDepth;
    Float discShare;
};

PlacedParticle placeParticle(ComposedProgram& program,
                             const ParticleFieldUniforms& field,
                             const ParticleViewUniforms& view,
                             const Float2& corner,
                             float minPixelRadius,
                             float core)
{
    auto inputs = ParticleMotion::FieldInputs<Float, UInt> {
        .x = {field.centre.x(), field.reach.x(), field.drift.x(), field.wander.x()},
        .y = {field.centre.y(), field.reach.y(), field.drift.y(), field.wander.y()},
        .z = {field.centre.z(), field.reach.z(), field.drift.z(), field.wander.z()},
        .time = field.centre.w(),
        .wanderSpeed = field.reach.w(),
        .minRadius = field.shape.x(),
        .maxRadius = field.shape.y(),
        .flickerRate = field.shape.z(),
        .flickerDepth = field.shape.w(),
        .lifeRate = field.drift.w(),
        .fadesLife = field.wander.w(),
        .seed = field.seed};

    auto state = ParticleMotion::evaluate<Float, UInt>(inputs, program.instanceId());
    auto centre = float3(state.x, state.y, state.z);
    auto inView = view.view * float4(centre, 1.f);
    auto viewDepth = -inView.z();

    auto pixelSize = max(viewDepth, 0.f) * view.target.z();
    auto drawnRadius = max(state.radius, max(pixelSize * minPixelRadius, 1e-6f));
    auto shrunk = state.radius / drawnRadius;
    auto blur = abs(
        circleOfConfusion(viewDepth, view.lens.x(), view.lens.y(), view.lens.z()));
    auto sprite =
        ParticleDefocus::defocus<Float>(drawnRadius, blur * pixelSize, core);
    auto nearFade = ParticleMotion::smoothRamp<Float>(viewDepth * field.fades.y());
    auto brightness = state.brightness * shrunk * shrunk * nearFade * sprite.dimming;
    auto shownRadius = select(brightness > 0.f, sprite.radius, 0.f);

    auto cornerInView = float4(inView.xy() + corner * shownRadius, inView.z(), 1.f);
    program.setPosition(view.projection * cornerInView);
    return {corner, centre, brightness, viewDepth, sprite.discShare};
}

Float softenAgainstScene(const ParticleFieldUniforms& field,
                         const ParticleViewUniforms& view,
                         const Float2& pixel,
                         const Float& viewDepth)
{
    auto behind = sampleLevel(view.sceneDepth, pixel * view.target.xy(), 0.f).z();
    auto softened = clamp((behind - viewDepth) * field.fades.x(), 0.f, 1.f);
    return select(view.target.w() > 0.5f, softened, 1.f);
}

// 1 at the sprite's centre, 0 at its rim.
Float insideOf(const Float2& corner)
{
    return clamp(1.f - dot(corner, corner), 0.f, 1.f);
}

Float3 scatteredFrom(const Uniform<Float4x4>& light,
                     const Float3& world,
                     const Float3& towardWorld,
                     const Float& anisotropy)
{
    auto toLight = light[0].xyz() - world;
    auto distanceSquared = dot(toLight, toLight);
    auto towardLight = toLight * rsqrt(max(distanceSquared, 1e-6f));
    auto cone = clamp(
        dot(light[2].xyz(), -towardLight) * light[3].x() + light[3].y(), 0.f, 1.f);
    auto range = light[0].w();
    auto ratio = distanceSquared / max(range * range, 1e-8f);
    auto window = clamp(1.f - ratio * ratio, 0.f, 1.f);
    auto rangeFade = select(range > 0.f, window * window, 1.f);
    auto phase = henyeyGreenstein(dot(towardLight, towardWorld), anisotropy);
    return light[1].xyz()
           * (cone * cone * rangeFade * phase
              / max(distanceSquared, nearestLitDistanceSquared));
}
} // namespace

void ParticleFieldUniforms::visit(ShaderVisitor& visitor)
{
    visitor("blocksParticleCentre", centre);
    visitor("blocksParticleReach", reach);
    visitor("blocksParticleDrift", drift);
    visitor("blocksParticleWander", wander);
    visitor("blocksParticleShape", shape);
    visitor("blocksParticleColour", colour);
    visitor("blocksParticleFades", fades);
    visitor("blocksParticleSeed", seed);
}

void ParticleFieldUniforms::set(const PackedParticleField& field)
{
    centre = field.centre;
    reach = field.reach;
    drift = field.drift;
    wander = field.wander;
    shape = field.shape;
    colour = field.colour;
    fades = field.fades;
    seed = field.seed;
}

ParticleViewUniforms::ParticleViewUniforms()
{
    sceneDepth.sampling = {TextureFilter::Nearest, TextureAddressMode::Clamp};
}

void ParticleViewUniforms::visit(ShaderVisitor& visitor)
{
    visitor("blocksParticleView", view);
    visitor("blocksParticleProjection", projection);
    visitor("blocksParticleTarget", target);
    visitor("blocksParticleLens", lens);
    visitor("blocksParticleSceneDepth", sceneDepth);
}

EmissiveParticleProgram::EmissiveParticleProgram()
{
    compile();
    setVertices(particleCorners);
}

void EmissiveParticleProgram::define()
{
    auto corner = vertexInput(&ParticleCornerVertex::position);
    auto placed = placeParticle(
        *this, field, view, corner, minEmissivePixelRadius, emissiveCore);

    auto across = varying(float3(placed.corner, placed.discShare));
    auto light =
        varying(float4(field.colour.xyz() * placed.brightness, placed.viewDepth));

    auto inside = insideOf(across.xy());
    auto glow = mix(
        ParticleDefocus::emissiveFalloff<Float>(inside),
        ParticleDefocus::discFalloff<Float>(inside, ParticleDefocus::emissiveMean),
        across.z());
    auto soft =
        softenAgainstScene(field, view, fragmentCoordinate().xy(), light.w());
    setFragment(float4(light.xyz() * (glow * soft), 0.f));
}

LitParticleProgram::LitParticleProgram()
{
    compile();
    setVertices(particleCorners);
}

void LitParticleProgram::reflectMembers(ShaderVisitor& visitor)
{
    field.visit(visitor);
    view.visit(visitor);
    sunShadow.visit(visitor);
    visitor("blocksParticleSunLight", sunLight);
    visitor("blocksParticleSunRadiance", sunRadiance);
    visitor("blocksParticleAmbient", ambient);
    visitor("blocksParticleEye", eye);

    for (int index = 0; index < maxParticleLights; ++index)
        visitor(lightNames[static_cast<size_t>(index)], lights[index]);
}

void LitParticleProgram::define()
{
    auto corner = vertexInput(&ParticleCornerVertex::position);
    auto placed =
        placeParticle(*this, field, view, corner, minLitPixelRadius, litCore);

    auto towardWorld = normalize(placed.centre - eye.xyz());
    auto anisotropy = field.colour.w();
    Float3 unshadowed = ambient.xyz();

    for (const auto& light: lights)
        unshadowed = unshadowed
                     + scatteredFrom(light, placed.centre, towardWorld, anisotropy);

    auto sunPhase =
        henyeyGreenstein(dot(normalize(sunLight.xyz()), -towardWorld), anisotropy);
    auto share = field.colour.xyz() * placed.brightness;

    auto across = varying(float3(placed.corner, placed.discShare));
    auto world = varying(placed.centre);
    auto steady = varying(float4(share * unshadowed, placed.viewDepth));
    auto fromSun = varying(share * sunRadiance.xyz() * sunPhase);

    auto sunVisibility = var(constant(1.f));
    ifThen(sunLight.w() > 0.5f,
           [&] { sunVisibility = sampleShadowInAir(*this, sunShadow, world); });

    auto soft =
        softenAgainstScene(field, view, fragmentCoordinate().xy(), steady.w());
    auto arriving = steady.xyz() + fromSun * sunVisibility.get();
    auto inside = insideOf(across.xy());
    auto spot =
        mix(ParticleDefocus::litFalloff<Float>(inside),
            ParticleDefocus::discFalloff<Float>(inside, ParticleDefocus::litMean),
            across.z());
    setFragment(float4(arriving * (spot * soft), 0.f));
}
} // namespace EACPModels::Blocks
