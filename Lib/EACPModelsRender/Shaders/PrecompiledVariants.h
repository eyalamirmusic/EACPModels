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

inline PbrFeatures withLocalLighting(PbrFeatures features)
{
    features.localLighting = true;
    return features;
}

inline PbrFeatures withInstances(PbrFeatures features)
{
    features.instances = true;
    return features;
}

inline PbrFeatures withoutParallax(PbrFeatures features)
{
    features.parallax = false;
    return features;
}

// The Conservatory demo's draws beside those it shares with the Vault: the
// textured ironwork, brass, oak, glazing and foliage (an alpha-masked leaf
// draws with the same variant as an opaque one), most repeated as instances,
// its one-off koi and butterflies, and the pieces with no textures.
inline eacp::Vector<PbrFeatures> conservatoryVariants()
{
    auto flat = [](PbrFeatures layer)
    { return withoutParallax(vaultTextured(layer)); };
    auto plain = PbrFeatures {
        .specularEnvironment = true, .shadows = true, .multiscatter = true};
    auto plainGlass = plain;
    plainGlass.transmission = true;

    auto variants = eacp::Vector<PbrFeatures> {
        withInstances(vaultTextured({})),
        withInstances(plain),
        plainGlass,
        flat({.specularExtension = true, .transmission = true}),
        flat({.clearcoat = true, .iridescence = true}),
        flat({.iridescence = true, .diffuseTransmission = true})};

    for (const auto& layer:
         {PbrFeatures {},
          PbrFeatures {.anisotropy = true},
          PbrFeatures {.clearcoat = true},
          PbrFeatures {.diffuseTransmission = true},
          PbrFeatures {.clearcoat = true, .diffuseTransmission = true},
          PbrFeatures {.sheen = true, .diffuseTransmission = true}})
    {
        variants.add(flat(layer));
        variants.add(withInstances(flat(layer)));
    }

    return variants;
}

inline PbrFeatures withWeather(PbrFeatures features)
{
    features.weather = true;
    return features;
}

// The Sunken Temple's draws: its stone, its glyphs and its leaves, one by one
// and instanced, all under its wind, its rain and its water's light.
inline eacp::Vector<PbrFeatures> templeVariants()
{
    auto stone = vaultTextured({});
    auto glyphs = vaultTextured({.emissiveTexture = true});
    auto leaves = withoutParallax(
        vaultTextured({.specularExtension = true, .diffuseTransmission = true}));
    auto variants = eacp::Vector<PbrFeatures> {};

    for (const auto& drawn:
         {stone, withoutParallax(stone), glyphs, withoutParallax(glyphs), leaves})
    {
        variants.add(withWeather(drawn));
        variants.add(withWeather(withInstances(drawn)));
    }

    return variants;
}

// The Raceway's draws beside those it shares with the demos above: its painted
// and rubbered road, grass and gravel, the fences and plants repeated along the
// lap, its lit screens and interiors, the crowd's clothing, and the cars' flaked
// paint and lacquered carbon.
inline eacp::Vector<PbrFeatures> racewayVariants()
{
    auto textured = [](PbrFeatures features)
    {
        features.baseColourTexture = true;
        features.specularEnvironment = true;
        features.shadows = true;
        features.multiscatter = true;
        return features;
    };

    return {
        textured({}),
        textured({.normalTexture = true}),
        textured({.normalTexture = true, .clearcoat = true}),
        textured({.metallicRoughnessTexture = true,
                  .occlusionTexture = true,
                  .clearcoat = true,
                  .flakes = true}),
        withoutParallax(vaultTextured({.specularExtension = true})),
        withInstances(textured({})),
        withInstances(textured({.normalTexture = true})),
        withInstances(textured({.specularExtension = true})),
        textured({.specularExtension = true, .diffuseTransmission = true}),
        withInstances(
            textured({.specularExtension = true, .diffuseTransmission = true})),
        textured({.emissiveTexture = true}),
        withInstances(textured({.emissiveTexture = true})),
        withInstances({.specularEnvironment = true,
                       .shadows = true,
                       .specularExtension = true,
                       .multiscatter = true}),
    };
}

// The Rally Cockpit's draws beside the untextured ones listed below:
// its road and verges, the instanced bark and leaves, and the car's paint, carbon,
// rubber and cloth.
inline eacp::Vector<PbrFeatures> rallyCockpitVariants()
{
    auto shadowed = [](PbrFeatures features)
    {
        features.specularEnvironment = true;
        features.shadows = true;
        return features;
    };
    auto surface = shadowed({.baseColourTexture = true,
                             .metallicRoughnessTexture = true,
                             .normalTexture = true,
                             .occlusionTexture = true});
    auto ground = surface;
    ground.specularExtension = true;

    return {
        surface,
        ground,
        withInstances(surface),
        withInstances(
            shadowed({.baseColourTexture = true, .specularExtension = true})),
        shadowed({.normalTexture = true}),
        shadowed({.normalTexture = true, .clearcoat = true}),
        shadowed({.normalTexture = true, .specularExtension = true, .sheen = true}),
        shadowed({.clearcoat = true}),
    };
}

inline PbrFeatures withScreenOcclusion(PbrFeatures features)
{
    features.screenOcclusion = true;
    return features;
}

// Overclock's draws, all on a wet street: its skinned fighters, then what they
// carry, the street itself and its repeated pieces.
inline eacp::Vector<PbrFeatures> overclockVariants()
{
    auto wet = [](PbrFeatures features)
    {
        features.specularEnvironment = true;
        features.shadows = true;
        features.multiscatter = true;
        features.weather = true;
        return features;
    };
    auto masonry = PbrFeatures {.baseColourTexture = true,
                                .metallicRoughnessTexture = true,
                                .occlusionTexture = true};
    auto detailed = masonry;
    detailed.normalTexture = true;
    auto cloth = PbrFeatures {.baseColourTexture = true, .normalTexture = true};
    auto skinned = [&](PbrFeatures features)
    {
        features.skinning = true;
        return wet(features);
    };
    auto morphed = [&](PbrFeatures features)
    {
        features.morphTargets = true;
        return skinned(features);
    };
    auto lacquered = detailed;
    lacquered.clearcoat = true;

    auto variants = eacp::Vector<PbrFeatures> {
        skinned({}),
        skinned({.baseColourTexture = true}),
        skinned(cloth),
        morphed(cloth),
        skinned({.baseColourTexture = true,
                 .metallicRoughnessTexture = true,
                 .normalTexture = true}),
        skinned(detailed),
        morphed(detailed),
        wet(lacquered),
        wet(cloth),
        wet({.baseColourTexture = true,
             .metallicRoughnessTexture = true,
             .normalTexture = true}),
        wet({.baseColourTexture = true, .specularExtension = true})};

    for (const auto& repeated:
         {PbrFeatures {},
          PbrFeatures {.baseColourTexture = true},
          PbrFeatures {.specularExtension = true},
          PbrFeatures {.baseColourTexture = true, .emissiveTexture = true},
          masonry,
          detailed})
    {
        variants.add(wet(repeated));
        variants.add(withInstances(wet(repeated)));
    }

    return variants;
}

// A draw of the Human demo's person, who stands in screen-space occlusion and is
// not ray traced.
inline PbrFeatures onPerson(PbrFeatures features)
{
    features.specularEnvironment = true;
    features.skinning = true;
    features.shadows = true;
    features.multiscatter = features.surfaceModel != SurfaceModel::Hair;
    return withScreenOcclusion(features);
}

inline PbrFeatures withExpressions(PbrFeatures features)
{
    features.morphTargets = true;
    return features;
}

inline PbrFeatures withSurfaceMaps(PbrFeatures features)
{
    features.baseColourTexture = true;
    features.metallicRoughnessTexture = true;
    features.normalTexture = true;
    features.occlusionTexture = true;
    return features;
}

// A realistic human's skin: untextured, for the tests and a first look, then the
// body, the head, lit through where it is thin, and the eyes' moist corners.
inline eacp::Vector<PbrFeatures> skinVariants()
{
    auto body = withSurfaceMaps({.surfaceModel = SurfaceModel::Skin});
    auto head = body;
    head.diffuseTransmission = true;
    auto eyeCorner =
        PbrFeatures {.clearcoat = true, .surfaceModel = SurfaceModel::Skin};

    return {{.specularEnvironment = true, .surfaceModel = SurfaceModel::Skin},
            {.specularEnvironment = true,
             .diffuseTransmission = true,
             .surfaceModel = SurfaceModel::Skin},
            withExpressions(onPerson(body)),
            withExpressions(onPerson(head)),
            withExpressions(onPerson(eyeCorner))};
}

// A realistic human's eyes: the eyeballs, the clearcoat their cornea, then the
// shade under the lids and the wet line along them.
inline eacp::Vector<PbrFeatures> eyeVariants()
{
    return {
        onPerson({.baseColourTexture = true,
                  .clearcoat = true,
                  .surfaceModel = SurfaceModel::Eye}),
        withExpressions(
            onPerson({.baseColourTexture = true, .specularExtension = true})),
        withExpressions(onPerson({.baseColourTexture = true, .clearcoat = true}))};
}

// A realistic human's hair: untextured, for the tests and a first look, the cards
// of the head, then the brows and lashes, which are plain geometry.
// RenderOptions::multiscatterSpecular leaves the strands as they are.
inline eacp::Vector<PbrFeatures> hairVariants()
{
    return {{.specularEnvironment = true, .surfaceModel = SurfaceModel::Hair},
            onPerson(withSurfaceMaps({.surfaceModel = SurfaceModel::Hair})),
            withExpressions(onPerson({}))};
}

// What else the Human demo draws: the teeth and tongue, the clothes, the shoes
// and the plain studio around them.
inline eacp::Vector<PbrFeatures> humanVariants()
{
    auto studio = PbrFeatures {
        .specularEnvironment = true, .shadows = true, .multiscatter = true};

    return {withExpressions(onPerson({.baseColourTexture = true})),
            onPerson(withSurfaceMaps({.sheen = true})),
            onPerson(withSurfaceMaps({})),
            withScreenOcclusion(studio)};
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

        {.specularEnvironment = true, .weather = true},
        {.specularEnvironment = true, .shadows = true, .weather = true},
        {.specularEnvironment = true,
         .shadows = true,
         .instances = true,
         .weather = true},
        {.specularEnvironment = true, .tracedLighting = true, .weather = true},
        {.specularEnvironment = true,
         .shadows = true,
         .tracedLighting = true,
         .weather = true},
        {.emissiveTexture = true,
         .specularEnvironment = true,
         .tracedLighting = true,
         .weather = true},
    };

    // The Vault draws each both ways: ray traced, as it starts, and without
    // once its T key turns the tracing off. Being the closed room of the demos,
    // it also draws both with a reflection probe.
    for (const auto& vault: vaultVariants())
    {
        variants.add(vault);
        variants.add(withTracedLighting(vault));
        variants.add(withLocalLighting(vault));
        variants.add(withLocalLighting(withTracedLighting(vault)));
    }

    for (const auto& conservatory: conservatoryVariants())
    {
        variants.add(conservatory);
        variants.add(withTracedLighting(conservatory));
    }

    for (const auto& temple: templeVariants())
    {
        variants.add(temple);
        variants.add(withTracedLighting(temple));
    }

    for (const auto& raceway: racewayVariants())
    {
        variants.add(raceway);
        variants.add(withTracedLighting(raceway));
    }

    // Its reflection probe is captured without the probe's light or occlusion,
    // some of it with variants the temple lists.
    for (const auto& overclock: overclockVariants())
    {
        if (!variants.contains(overclock))
            variants.add(overclock);

        variants.add(withScreenOcclusion(withLocalLighting(overclock)));
    }

    // Untraced, it shades per sample (precompiledPerSamplePbrVariants).
    for (const auto& rally: rallyCockpitVariants())
        variants.add(withTracedLighting(rally));

    for (const auto& skin: skinVariants())
        variants.add(skin);

    for (const auto& eye: eyeVariants())
        variants.add(eye);

    for (const auto& hair: hairVariants())
        variants.add(hair);

    for (const auto& human: humanVariants())
        variants.add(human);

    return variants;
}

// PbrShader's sets at PbrShadingRate::PerSample, a shader of its own: the Rally
// Cockpit's draws without ray tracing, its untextured pieces and glass included.
inline eacp::Vector<PbrFeatures> precompiledPerSamplePbrVariants()
{
    auto variants = rallyCockpitVariants();
    variants.add({.specularEnvironment = true, .shadows = true});
    variants.add(
        {.specularEnvironment = true, .shadows = true, .transmission = true});
    return variants;
}

// PbrShader's sets at PbrOutput::SkinLayers, a shader of its own.
inline eacp::Vector<PbrFeatures> precompiledSkinLayerVariants()
{
    return skinVariants();
}

// The solid caster, Overclock's fighters, the Human demo's hair, then the
// Conservatory's and the temple's leaves.
inline eacp::Vector<ShadowCasterFeatures> precompiledShadowCasterVariants()
{
    return {{.instances = true},
            {.skinning = true},
            {.skinning = true, .morphTargets = true},
            {.baseColourTexture = true, .alphaMasked = true, .skinning = true},
            {.baseColourTexture = true, .alphaMasked = true},
            {.baseColourTexture = true, .alphaMasked = true, .instances = true}};
}

// The prepass draws the tests and demos make with temporal antialiasing on.
inline eacp::Vector<GBufferFeatures> precompiledGBufferVariants()
{
    return {
        {.metallicRoughnessTexture = true},
        {.metallicRoughnessTexture = true, .parallax = true},
        {.metallicRoughnessTexture = true, .instances = true},
        {.metallicRoughnessTexture = true, .instances = true, .parallax = true},
        {.instances = true},
        {.skinning = true},
        {.morphTargets = true},
        {.skinning = true, .morphTargets = true},
        {.metallicRoughnessTexture = true, .skinning = true},
        {.metallicRoughnessTexture = true, .skinning = true, .morphTargets = true},
        {.baseColourTexture = true, .alphaMasked = true},
        {.baseColourTexture = true, .alphaMasked = true, .instances = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .alphaMasked = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .alphaMasked = true,
         .instances = true},
        {.baseColourTexture = true,
         .metallicRoughnessTexture = true,
         .alphaMasked = true,
         .skinning = true,
         .hair = true}};
}

// One tone curve per Tonemapper.
inline eacp::Vector<GPU::OverrideValues> precompiledTonemapVariants()
{
    auto variants = eacp::Vector<GPU::OverrideValues> {};

    for (auto tonemapper: listAllTonemappers())
        variants.add(makeTonemapOverrides(tonemapper));

    return variants;
}

template <typename Features, typename... Output>
eacp::Vector<GPU::OverrideValues> overridesOf(const eacp::Vector<Features>& variants,
                                              Output... output)
{
    auto overrides = eacp::Vector<GPU::OverrideValues> {};

    for (const auto& features: variants)
        overrides.add(features.overrides(output...));

    return overrides;
}
} // namespace EACPModels::Render
