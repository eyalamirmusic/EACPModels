#pragma once

#include <EACPModelsBlocks/Shading/Hair.h>
#include <EACPModelsBlocks/Trace/TraceSampling.h>
#include <eacp/GPU/GPU.h>

#include <numbers>

// How PbrShader lights hair drawn as cards, and how it and GBufferShader cut the
// cards out. Header-only, for the shader tool.
namespace EACPModels::Render::HairShading
{
using namespace eacp::GPU;

// The hair a light crosses before about a third of it is left, in metres.
inline constexpr auto depthOfShadow = 0.012f;

// How many depths a shadow is read at.
inline constexpr auto shadowReads = 3.f;
inline constexpr auto reducedShadowReads = 2.f;

// The sharpest the environment is mirrored: a strand sends each direction's
// light out over a cone, never to one point.
inline constexpr auto smoothestReflection = 0.5f;

// How much of the light behind the hair's outline comes through its thin edge.
inline constexpr auto ambientThroughEdge = 0.5f;

// How much of ScreenOcclusion's contact shadow hair takes: between strands it
// finds contact everywhere.
inline constexpr auto contactShare = 0.5f;

// How much alpha each mip level past the first takes from a card's strands,
// given back so that a plain cutoff does not thin the hair with distance.
inline constexpr auto alphaLostPerLevel = 0.25f;

// Of `reads` evenly likely depths, the one numbered `read`, in metres: light
// fades exponentially through the hair, so each stands for as much of it.
inline Float shadowDepth(const Float& read, const Float& reads)
{
    return log(1.f - (read + 0.5f) / reads) * -depthOfShadow;
}

// A material's roughness is that of a whole card, whose strands do not quite lie
// alongside one another. One strand's own is this much of it, though never under
// what the cuticle's scales leave it.
inline constexpr auto strandShareOfRoughness = 0.7f;
inline constexpr auto smoothestStrand = 0.3f;

inline Float strandRoughness(const Float& roughness)
{
    return min(roughness, max(roughness * strandShareOfRoughness, smoothestStrand));
}

// What is left of the light through a strand where more hair lies behind it.
inline constexpr auto throughDenseHair = 0.3f;

// The same where hair is lit from behind: its outline is a few strands deep.
inline constexpr auto throughOutline = 0.5f;

// How much of a shadow's depth goes into deepening the colour. More turns brown
// hair red wherever it lies in the shade of its own strands.
inline constexpr auto shadowTint = 0.2f;

// The least and the most that the strands' relief leaves of a card's light.
inline constexpr auto leastRelief = 0.35f;
inline constexpr auto mostRelief = 1.5f;

// How much one strand differs from the next: its cuticle's tilt in radians, and
// its roughness as a share, either way.
inline constexpr auto tiltVariation = 0.08f;
inline constexpr auto roughnessVariation = 0.25f;

// A strand and a lock of them across a card's texture, in texels.
inline constexpr auto texelsPerStrand = 5.f;
inline constexpr auto texelsPerLock = 37.f;

// Noise from -1 to 1 that changes from one band across the card to the next, and
// goes before the bands are too narrow to draw. `place` counts bands.
inline Float bandNoise(const Float& place)
{
    auto band = floor(place);
    auto between = smoothstep(0.f, 1.f, place - band);
    auto valueOf = [](const Float& at)
    { return Blocks::traceUnitFloat(Blocks::traceHash(toUInt(toInt(at)))); };
    auto first = valueOf(band);
    auto second = valueOf(band + 1.f);
    auto fade = 1.f - smoothstep(0.4f, 1.f, fwidth(place));
    return ((first + (second - first) * between) * 2.f - 1.f) * fade;
}

// How this strand differs from the card's average, from -1 to 1. Strands run
// along u, as the tangent does. In a fragment shader only, outside any branch.
inline Float strandDifference(const Float2& uv, const Float2& textureSize)
{
    auto texel = uv.y() * textureSize.y();
    auto strands = bandNoise(texel / texelsPerStrand);
    auto locks = bandNoise(texel / texelsPerLock + 0.5f);
    auto isDrawn = step(texelsPerLock * 2.f, textureSize.y());
    return (strands * 0.6f + locks * 0.4f) * isDrawn;
}

// The hair and head, in metres, straight through from the side away from a light.
inline constexpr auto depthOfHead = 0.1f;

// A lobe's roughness under a rect light, which has no shadow map.
struct RectLightRoughness
{
    Float value;
};

// hairScattering and light straight through one strand send back about the square
// root of the colour. They are scaled by that root again, so that hair looks as its
// texture was painted: brown hair turned blond without.
struct Strand
{
    // Per unit of light from l, the strand's cosine included.
    Float3 lightFrom(const Float3& l,
                     const Float3& v,
                     const Float& roughness,
                     const Float& visibility,
                     const Float& occlusion) const
    {
        auto angles = Blocks::hairAngles(along, v, l);
        auto shaped = Blocks::HairSurfaceValues {colour, roughness, cuticleShift};
        auto lobes = Blocks::hairLobes(shaped, angles);
        auto shine = reflectionShare(l, v) * occlusion * occlusion;
        auto reflected = float3(lobes.r, lobes.r, lobes.r) * shine;
        auto crossed = lobes.tt * sqrt(colour) * (throughShare(l) * occlusion);
        auto twiceCrossed = select(withoutTrt, none, lobes.trt) * shine;
        auto tintingLight = 1.f - (1.f - visibility) * shadowTint;
        auto scattered = Blocks::hairScattering(colour, angles, tintingLight)
                         * sqrt(colour) * (relief(l) * occlusion);
        return (reflected + crossed + twiceCrossed + scattered) * visibility;
    }

    Float3 lightFrom(const Float3& l,
                     const Float3& v,
                     const RectLightRoughness& roughness,
                     const Float& visibility,
                     const Float& occlusion) const
    {
        return lightFrom(
            l, v, roughness.value, visibility * shareThroughHead(l), occlusion);
    }

    // In place of a shadow map: what is left of light that crosses a round head to
    // get here, which fades softly from the head's outline on.
    Float shareThroughHead(const Float3& l) const
    {
        return exp(min(dot(cardNormal, l), 0.f) * (depthOfHead / depthOfShadow));
    }

    // What hairScattering sends on of light from everywhere. Of light along the
    // strand it is the same in every direction, which is the sphere's mean.
    Float3 scatteredAmbient(const Float3& v) const
    {
        auto lengthwise =
            Blocks::HairAngleValues {none.x() + 1.f, none.x(), none.x()};
        constexpr auto sphere = 4.f * std::numbers::pi_v<float>;
        return Blocks::hairScattering(colour, lengthwise, none.x() + 1.f)
               * sqrt(colour) * (sphere * relief(v));
    }

    // The share of a dense layer's strands that both the light and the eye
    // reach (Lommel and Seeliger's law), 1 where the light is the higher of the
    // two. None of it comes from a side turned away from the light.
    Float reflectionShare(const Float3& l, const Float3& v) const
    {
        auto lit = max(dot(normal, l), 0.f);
        auto seen = max(dot(normal, v), 0.05f);
        return min(lit * 2.f / (lit + seen), 1.f);
    }

    // Light crosses a strand towards the eye only where hair is lit from behind:
    // on the side it falls on, what has crossed one strand meets the next.
    Float throughShare(const Float3& l) const
    {
        auto lit = smoothstep(-0.2f, 0.2f, dot(cardNormal, l));
        return throughOutline + lit * (throughDenseHair - throughOutline);
    }

    // How much more of the light from l the strands here catch than their card,
    // whose own share is in the light already.
    Float relief(const Float3& l) const
    {
        return clamp(dot(normal - cardNormal, l) + 1.f, leastRelief, mostRelief);
    }

    // The normal that mirrors for it: across the strand, towards the viewer.
    Float3 facing(const Float3& v) const
    {
        return normalize(v * 1.001f - along * dot(v, along));
    }

    // Unit, from root to tip.
    Float3 along;
    Float3 colour;
    Float cuticleShift;
    // The normal map's, and the mesh's without it, both on the viewer's side.
    Float3 normal;
    Float3 cardNormal;
    Bool withoutTrt;
    Float3 none;
};

// A lobe's roughness under a light that fills `solidAngleOverPi` of the
// strand's surroundings: as wide as the two together.
inline RectLightRoughness widenedRoughness(const Float& roughness,
                                           const Float& solidAngleOverPi)
{
    auto width = roughness * roughness;
    return {sqrt(sqrt(min(width * width + solidAngleOverPi * 0.25f, 1.f)))};
}

// The card's alpha in place of what its mip levels averaged away.
inline Float alphaKeptAtDistance(const Float& alpha,
                                 const Float2& uv,
                                 const Float2& textureSize)
{
    auto texelsPerPixel =
        max(length(dfdx(uv) * textureSize), length(dfdy(uv) * textureSize));
    return alpha * (log2(max(texelsPerPixel, 1.f)) * alphaLostPerLevel + 1.f);
}

// Whether no strand covers this pixel. `step` is hairAlphaStep's: 0 for the
// plain cutoff, otherwise one more than the temporal resolve's frame.
inline Bool isCutAway(const Float& alpha,
                      const Float& cutoff,
                      const Float& step,
                      const Float2& pixel,
                      const Float& distance,
                      const Float2& uv,
                      const Float2& textureSize)
{
    auto hashed = Blocks::hairResolvedAlphaThreshold(
        pixel, distance, toUInt(max(step - 1.f, 0.f)));
    auto kept = alphaKeptAtDistance(alpha, uv, textureSize);
    auto isHashed = step > 0.5f;
    return select(isHashed, alpha, kept) < select(isHashed, hashed, cutoff);
}
} // namespace EACPModels::Render::HairShading
