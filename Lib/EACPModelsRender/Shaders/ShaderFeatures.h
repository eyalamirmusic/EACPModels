#pragma once

#include <eacp/GPU/Codegen/OverrideValues.h>

// Header-only, so the build's shader tool, which cannot link the library, lists
// the same variants the renderer draws with (ShaderSet.cpp).
namespace EACPModels::Render
{
namespace GPU = eacp::GPU;

// How often a multisampled pass runs PbrShader's fragment stage: once per
// pixel, as MSAA does (edges are antialiased, what is inside a pixel is
// shaded at one point), or once per covered sample, which also antialiases
// shading that changes within a pixel - a highlight running along a tube a
// pixel wide - at the cost of shading each sample. A shader of its own each
// (its varyings are interpolated differently), not an override; a
// single-sampled target shades per pixel either way.
enum class PbrShadingRate
{
    PerPixel,
    PerSample
};

// The PbrShader variant a draw needs: each flag is one of the shader's
// overrideConstant<Bool>s, so a pipeline is keyed by these plus its state.
struct PbrFeatures
{
    bool baseColourTexture = false;
    bool metallicRoughnessTexture = false;
    bool normalTexture = false;
    bool occlusionTexture = false;
    bool emissiveTexture = false;
    bool unlit = false;
    bool specularEnvironment = false;
    bool encodeForDisplay = false;
    bool skinning = false;
    bool morphTargets = false;
    bool shadows = false;
    bool instances = false;
    bool specularExtension = false;
    bool clearcoat = false;
    bool transmission = false;
    bool volume = false;
    bool sheen = false;
    bool anisotropy = false;
    bool iridescence = false;
    bool dispersion = false;
    bool diffuseTransmission = false;
    bool flakes = false;
    bool parallax = false;
    bool multiscatter = false;
    bool tracedLighting = false;
    // ScreenOcclusion's result in the traced lighting's place.
    bool screenOcclusion = false;

    // Wind, wetness and the water surface's caustics together, as the frame
    // turns any of them on: one flag, so they double the variants once.
    bool weather = false;

    // Light captured in the room (PbrEnvironment::local) in place of the
    // environment's.
    bool localLighting = false;

    bool operator==(const PbrFeatures&) const = default;

    GPU::OverrideValues overrides() const
    {
        auto values = GPU::OverrideValues {};
        values.set("hasBaseColourTexture", baseColourTexture);
        values.set("hasMetallicRoughnessTexture", metallicRoughnessTexture);
        values.set("hasNormalTexture", normalTexture);
        values.set("hasOcclusionTexture", occlusionTexture);
        values.set("hasEmissiveTexture", emissiveTexture);
        values.set("unlit", unlit);
        values.set("hasSpecularEnvironment", specularEnvironment);
        values.set("encodeForDisplay", encodeForDisplay);
        values.set("hasSkinning", skinning);
        values.set("hasMorphTargets", morphTargets);
        values.set("hasShadows", shadows);
        values.set("hasInstances", instances);
        values.set("hasSpecularExtension", specularExtension);
        values.set("hasClearcoat", clearcoat);
        values.set("hasTransmission", transmission);
        values.set("hasVolume", volume);
        values.set("hasSheen", sheen);
        values.set("hasAnisotropy", anisotropy);
        values.set("hasIridescence", iridescence);
        values.set("hasDispersion", dispersion);
        values.set("hasDiffuseTransmission", diffuseTransmission);
        values.set("hasFlakes", flakes);
        values.set("hasParallax", parallax);
        values.set("multiscatterSpecular", multiscatter);
        values.set("hasTracedLighting", tracedLighting);
        values.set("hasScreenOcclusion", screenOcclusion);
        values.set("hasWeather", weather);
        values.set("hasLocalLighting", localLighting);
        return values;
    }
};

// The GBufferShader variant a prepass draw needs, as PbrFeatures is PbrShader's.
struct GBufferFeatures
{
    bool baseColourTexture = false;
    bool metallicRoughnessTexture = false;
    bool alphaMasked = false;
    bool skinning = false;
    bool morphTargets = false;
    bool instances = false;
    bool parallax = false;

    bool operator==(const GBufferFeatures&) const = default;

    GPU::OverrideValues overrides() const
    {
        auto values = GPU::OverrideValues {};
        values.set("hasBaseColourTexture", baseColourTexture);
        values.set("hasMetallicRoughnessTexture", metallicRoughnessTexture);
        values.set("alphaMasked", alphaMasked);
        values.set("hasSkinning", skinning);
        values.set("hasMorphTargets", morphTargets);
        values.set("hasInstances", instances);
        values.set("hasParallax", parallax);
        return values;
    }
};

// The ShadowCasterShader variant a caster needs, as PbrFeatures is PbrShader's.
struct ShadowCasterFeatures
{
    bool baseColourTexture = false;
    bool alphaMasked = false;
    bool skinning = false;
    bool morphTargets = false;
    bool instances = false;

    bool operator==(const ShadowCasterFeatures&) const = default;

    GPU::OverrideValues overrides() const
    {
        auto values = GPU::OverrideValues {};
        values.set("hasBaseColourTexture", baseColourTexture);
        values.set("hasSkinning", skinning);
        values.set("hasMorphTargets", morphTargets);
        values.set("alphaMasked", alphaMasked);
        values.set("hasInstances", instances);
        return values;
    }
};
} // namespace EACPModels::Render
