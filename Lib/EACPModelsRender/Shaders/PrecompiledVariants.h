#pragma once

#include "ShaderFeatures.h"
#include "TonemapShader.h"

#include <eacp/Core/Utils/Containers.h>

// The override sets precompiled beside each shader's defaults (ShaderSet.cpp).
// Metal and Vulkan specialise one blob at load and need none of these; D3D12
// compiles a set that is not listed from source on first use, and logs "no
// shader set lists its override values" with its EACP_OVERRIDE_<id> defines.
// These are the sets the apps' --check runs and the test suites draw with, the
// bundled and Khronos sample assets included. Header-only, for the shader tool.
namespace EACPModels::Render
{
// A Vault texture set (albedo, ORM, normal and height maps) on a shadowed,
// multiscatter variant with the layer `layer` turns on.
inline PbrFeatures vaultTextured(PbrFeatures layer)
{
    layer.parallax = true;
    layer.baseColourTexture = true;
    layer.metallicRoughnessTexture = true;
    layer.normalTexture = true;
    layer.occlusionTexture = true;
    layer.specularEnvironment = true;
    layer.shadows = true;
    layer.multiscatter = true;
    return layer;
}

// The Vault demo's draws: shadowed, multiscatter, its texture sets on the
// layered materials.
inline eacp::Vector<PbrFeatures> vaultVariants()
{
    return {
        {.specularEnvironment = true, .shadows = true, .multiscatter = true},
        {.specularEnvironment = true,
         .shadows = true,
         .clearcoat = true,
         .multiscatter = true},
        {.specularEnvironment = true,
         .shadows = true,
         .transmission = true,
         .volume = true,
         .multiscatter = true},
        {.specularEnvironment = true,
         .shadows = true,
         .transmission = true,
         .volume = true,
         .dispersion = true,
         .multiscatter = true},
        {.specularEnvironment = true,
         .shadows = true,
         .transmission = true,
         .iridescence = true,
         .multiscatter = true},
        vaultTextured({}),
        vaultTextured({.clearcoat = true}),
        vaultTextured({.sheen = true}),
        vaultTextured({.anisotropy = true}),
        vaultTextured({.iridescence = true}),
        vaultTextured({.diffuseTransmission = true}),
    };
}

inline PbrFeatures withTracedLighting(PbrFeatures features)
{
    features.tracedLighting = true;
    return features;
}

inline eacp::Vector<PbrFeatures> precompiledPbrVariants()
{
    auto variants = eacp::Vector<PbrFeatures> {
        {.specularEnvironment = true},
        {.baseColourTexture = true, .specularEnvironment = true},
        {.metallicRoughnessTexture = true, .specularEnvironment = true},
        {.normalTexture = true, .specularEnvironment = true},
        {.emissiveTexture = true, .specularEnvironment = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .specularEnvironment = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .normalTexture = true,
         .specularEnvironment = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .normalTexture = true,
         .occlusionTexture = true,
         .specularEnvironment = true},

        {.specularEnvironment = true, .shadows = true},
        {.specularEnvironment = true, .instances = true},
        {.specularEnvironment = true, .shadows = true, .instances = true},
        {.specularEnvironment = true, .skinning = true},
        {.baseColourTexture = true, .specularEnvironment = true, .skinning = true},
        {.specularEnvironment = true, .morphTargets = true},
        {.baseColourTexture = true,
         .specularEnvironment = true,
         .morphTargets = true},
        {.baseColourTexture = true,
         .occlusionTexture = true,
         .specularEnvironment = true,
         .morphTargets = true},

        {.unlit = true, .specularEnvironment = true},
        {.baseColourTexture = true, .unlit = true, .specularEnvironment = true},
        {.unlit = true, .specularEnvironment = true, .skinning = true},
        {.baseColourTexture = true,
         .unlit = true,
         .specularEnvironment = true,
         .skinning = true},
        {.unlit = true, .specularEnvironment = true, .morphTargets = true},
        {.baseColourTexture = true,
         .unlit = true,
         .specularEnvironment = true,
         .morphTargets = true},
        {.baseColourTexture = true,
         .occlusionTexture = true,
         .unlit = true,
         .specularEnvironment = true,
         .morphTargets = true},
        {.unlit = true, .specularEnvironment = true, .instances = true},

        {.specularEnvironment = true, .specularExtension = true},
        {.specularEnvironment = true, .clearcoat = true},
        {.normalTexture = true, .specularEnvironment = true, .clearcoat = true},
        {.specularEnvironment = true, .transmission = true},
        {.baseColourTexture = true,
         .specularEnvironment = true,
         .transmission = true},
        {.metallicRoughnessTexture = true,
         .specularEnvironment = true,
         .transmission = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .specularEnvironment = true,
         .transmission = true},
        {.specularEnvironment = true, .shadows = true, .transmission = true},
        {.specularEnvironment = true, .transmission = true, .volume = true},
        {.specularEnvironment = true,
         .instances = true,
         .transmission = true,
         .volume = true},
        {.metallicRoughnessTexture = true,
         .specularEnvironment = true,
         .transmission = true,
         .volume = true},
        {.specularEnvironment = true,
         .specularExtension = true,
         .transmission = true,
         .volume = true},

        {.specularEnvironment = true, .sheen = true},
        {.specularEnvironment = true, .anisotropy = true},
        {.specularEnvironment = true, .iridescence = true},
        {.specularEnvironment = true,
         .transmission = true,
         .volume = true,
         .dispersion = true},
        {.specularEnvironment = true, .diffuseTransmission = true},
        {.specularEnvironment = true, .clearcoat = true, .flakes = true},
        {.specularEnvironment = true, .multiscatter = true},

        {.specularEnvironment = true, .tracedLighting = true},
        {.specularEnvironment = true, .shadows = true, .tracedLighting = true},
        {.specularEnvironment = true, .transmission = true, .tracedLighting = true},
        {.specularEnvironment = true,
         .shadows = true,
         .transmission = true,
         .tracedLighting = true},
        {.specularEnvironment = true,
         .transmission = true,
         .volume = true,
         .tracedLighting = true},
        {.specularEnvironment = true,
         .shadows = true,
         .transmission = true,
         .volume = true,
         .tracedLighting = true},
    };

    // The Vault draws each both ways: ray traced, as it starts, and without
    // once its T key turns the tracing off.
    for (const auto& vault: vaultVariants())
    {
        variants.add(vault);
        variants.add(withTracedLighting(vault));
    }

    return variants;
}

inline eacp::Vector<ShadowCasterFeatures> precompiledShadowCasterVariants()
{
    return {{.instances = true}};
}

// The prepass draws the tests and demos make with temporal antialiasing on.
inline eacp::Vector<GBufferFeatures> precompiledGBufferVariants()
{
    return {{.metallicRoughnessTexture = true},
            {.metallicRoughnessTexture = true, .parallax = true},
            {.instances = true},
            {.skinning = true},
            {.morphTargets = true},
            {.baseColourTexture = true, .alphaMasked = true}};
}

// One tone curve per Tonemapper.
inline eacp::Vector<GPU::OverrideValues> precompiledTonemapVariants()
{
    auto variants = eacp::Vector<GPU::OverrideValues> {};

    for (auto tonemapper: listAllTonemappers())
        variants.add(makeTonemapOverrides(tonemapper));

    return variants;
}

template <typename Features>
eacp::Vector<GPU::OverrideValues> overridesOf(const eacp::Vector<Features>& variants)
{
    auto overrides = eacp::Vector<GPU::OverrideValues> {};

    for (const auto& features: variants)
        overrides.add(features.overrides());

    return overrides;
}
} // namespace EACPModels::Render
