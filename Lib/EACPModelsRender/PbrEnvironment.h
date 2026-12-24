#pragma once

#include "Environment/AtmosphereLighting.h"
#include "Environment/EnvironmentLighting.h"
#include "Environment/ReflectionProbe.h"

#include <EACPModels/Common.h>
#include <EACPModels/Lighting/SphericalHarmonics.h>
#include <EACPModels/Maths/Bounds.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// Light captured in the room itself, read in place of the environment's.
//
// specularCube is prefiltered as PbrEnvironment's is, holds absolute radiance
// and was captured at origin; its lookups are projected onto the walls of
// roomBounds (LocalReflections.h), or not at all where those are empty or
// leave origin out.
struct LocalLighting
{
    const GPU::Texture* specularCube = nullptr;
    float specularMaxLevel = 0.f;
    Vec3 origin;
    Bounds roomBounds;

    bool hasSpecular() const
    {
        return specularCube != nullptr && specularCube->isValid();
    }

    // None for null, as Renderer::reflectionProbe is until its probe is ready.
    static LocalLighting from(const ReflectionProbe* probe)
    {
        if (probe == nullptr)
            return {};

        const auto& settings = probe->getSettings();
        return {.specularCube = &probe->specularCube(),
                .specularMaxLevel = probe->maxLevel(),
                .origin = settings.position,
                .roomBounds = settings.roomBounds};
    }
};

// The image-based lighting PbrShader reads for one draw.
//
// irradiance is EnvironmentLighting's IrradianceSH: the cosine convolution,
// the basis constants and 1/pi already folded in, evaluated in the shader by
// evaluateIrradianceSH (ShIrradiance.h), so a constant environment of radiance
// L is c0 = L and lights a white Lambertian surface to L.
//
// specularCube is a GGX-prefiltered cube whose level m holds perceptual
// roughness m / specularMaxLevel, sampled at roughness * specularMaxLevel
// along the world-space reflection vector. brdfLut is the split-sum table
// sampled at uv = (n . v, perceptual roughness), roughness 0 in the top row,
// .r the F0 scale and .g the bias. Without both (an environment not baked
// yet) the specular ambient comes from the SH and an analytic fit of the same
// table.
//
// intensity scales the whole environment: the SH and the prefiltered cube.
struct PbrEnvironment
{
    IrradianceSH irradiance;
    const GPU::Texture* specularCube = nullptr;
    const GPU::Texture* brdfLut = nullptr;
    float specularMaxLevel = 0.f;
    float intensity = 1.f;

    // Scales the prefiltered cube alone, to where a live sky has got to since
    // the cube was drawn (AtmosphereLighting::specularMatch).
    float specularMatch = 1.f;

    // Replaces specularCube in PbrShader's lookups, unscaled by intensity; the
    // BRDF table and the irradiance stay the environment's.
    LocalLighting local;

    // What to scale the prefiltered cube by.
    float specularIntensity() const { return intensity * specularMatch; }

    bool hasSpecular() const
    {
        return specularCube != nullptr && brdfLut != nullptr
               && specularCube->isValid() && brdfLut->isValid();
    }

    // Uniform radiance from every direction, without a specular cube.
    static PbrEnvironment constant(const Vec3& radiance)
    {
        auto environment = PbrEnvironment {};
        environment.irradiance = IrradianceSH::constant(radiance);
        return environment;
    }

    // A grey ambient for a renderer whose environment has not been baked.
    static PbrEnvironment neutral() { return constant({0.3f, 0.3f, 0.3f}); }

    static PbrEnvironment from(const AtmosphereLighting& lighting,
                               float intensity = 1.f)
    {
        auto environment = fromLighting(lighting, intensity);

        if (environment.hasSpecular())
            environment.specularMatch = lighting.specularMatch();

        return environment;
    }

    static PbrEnvironment from(const EnvironmentLighting& lighting,
                               float intensity = 1.f)
    {
        return fromLighting(lighting, intensity);
    }

private:
    template <typename Lighting>
    static PbrEnvironment fromLighting(const Lighting& lighting, float intensity)
    {
        if (!lighting.isValid())
            return neutral();

        auto environment = PbrEnvironment {};
        environment.irradiance = lighting.irradiance();
        environment.intensity = intensity;

        if (lighting.isBaked())
        {
            environment.specularCube = &lighting.specularCube();
            environment.brdfLut = &lighting.brdfLut();
            environment.specularMaxLevel = lighting.specularMaxLevel();
        }

        return environment;
    }
};
} // namespace EACPModels::Render
