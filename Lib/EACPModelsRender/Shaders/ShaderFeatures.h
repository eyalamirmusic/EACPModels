#pragma once

#include <EACPModels/Model/Material.h>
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

// What PbrShader's fragment stage writes: the lit colour, or skin in the three
// parts SkinLayers wants (skinLightTarget and on), for its diffuse light to be
// spread on its own. A shader of its own each, as the targets are not an
// override.
enum class PbrOutput
{
    Colour,
    SkinLayers
};

// PbrOutput::SkinLayers' targets. Diffuse light without the skin's colour, the
// view depth in metres in alpha.
inline constexpr auto skinLightTarget = 0;

// The colour the light is then multiplied by, the widest scatter radius in
// metres in alpha.
inline constexpr auto skinColourTarget = 1;

// The shine and everything else skin sends to the eye, 1 in alpha.
inline constexpr auto skinShineTarget = 2;

// The PbrShader variant a draw needs: each member is one of the shader's
// override constants, so a pipeline is keyed by these plus its state.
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

    // The one Int override: what the surface is made of, by its enum value.
    SurfaceModel surfaceModel = SurfaceModel::Standard;

    // Hair alone: without its second, coloured highlight and with fewer reads
    // of its shadow (RenderOptions::reducedHair).
    bool reducedHair = false;

    bool operator==(const PbrFeatures&) const = default;

    GPU::OverrideValues overrides(PbrOutput output = PbrOutput::Colour) const
    {
        auto values = GPU::OverrideValues {};

        // The skin layers are never encoded, and declare no override for it.
        if (output == PbrOutput::Colour)
            values.set("encodeForDisplay", encodeForDisplay);

        values.set("hasBaseColourTexture", baseColourTexture);
        values.set("hasMetallicRoughnessTexture", metallicRoughnessTexture);
        values.set("hasNormalTexture", normalTexture);
        values.set("hasOcclusionTexture", occlusionTexture);
        values.set("hasEmissiveTexture", emissiveTexture);
        values.set("unlit", unlit);
        values.set("hasSpecularEnvironment", specularEnvironment);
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
        values.set("surfaceModel", static_cast<int>(surfaceModel));
        values.set("reducedHair", reducedHair);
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

    // Cut out as PbrShader cuts out SurfaceModel::Hair.
    bool hair = false;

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
        values.set("isHair", hair);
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
