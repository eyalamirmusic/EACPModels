#pragma once

#include "../Tonemap.h"
#include "FullscreenTriangle.h"

#include <EACPModelsBlocks/Bloom/BloomComposite.h>
#include <EACPModelsBlocks/Exposure/ExposureUniforms.h>
#include <EACPModelsBlocks/Grading/ColourGrading.h>
#include <EACPModelsBlocks/Lens/Lens.h>
#include <EACPModelsBlocks/Shading/ToneCurve.h>
#include <eacp/GPU/GPU.h>

namespace EACPModels::Render
{
// The blocks' tone curve a Tonemapper draws with. Clamp has none: it is the
// clamp and sRGB encode alone, which TonemapShader adds to ToneCurve::None.
inline Blocks::ToneCurve toneCurveFor(Tonemapper tonemapper)
{
    switch (tonemapper)
    {
        case Tonemapper::KhronosPbrNeutral:
            return Blocks::ToneCurve::KhronosNeutral;
        case Tonemapper::AcesHill:
            return Blocks::ToneCurve::Aces;
        case Tonemapper::Clamp:
            break;
    }

    return Blocks::ToneCurve::None;
}

inline eacp::Vector<Tonemapper> listAllTonemappers()
{
    return {Tonemapper::KhronosPbrNeutral, Tonemapper::AcesHill, Tonemapper::Clamp};
}

inline eacp::GPU::OverrideValues makeTonemapOverrides(Tonemapper tonemapper)
{
    auto values = eacp::GPU::OverrideValues {};
    Blocks::setToneCurve(values, toneCurveFor(tonemapper));
    return values;
}

// What the tonemap pass reads: the HDR target alone, or the HDR target with
// the blocks' Bloom result added first. Each is a shader of its own, so
// the pass without bloom samples nothing more than it did before bloom.
enum class TonemapInput
{
    Scene,
    SceneWithBloom
};

// Exposes the HDR target and maps it to the drawable through the blocks'
// tone curves, chosen by the blocksToneCurve override (makeTonemapOverrides),
// so each pipeline holds one curve. The exposure is the manual one or the
// blocks' AutoExposure's (autoExposure), and the blocks' colour grading
// follows the curve. The blocks' Lens bends the scene and darkens its corners
// before the exposure and leaves its grain last. All of them are left out by
// uniforms rather than variants.
struct TonemapShader final : Blocks::ComposedProgram
{
    eacp::GPU::Uniform<eacp::GPU::Texture2D> hdrImage;
    eacp::GPU::Uniform<eacp::GPU::Float> exposure;
    Blocks::ExposureUniforms autoExposure;
    Blocks::ColourGradingUniforms grading;
    Blocks::LensUniforms lens;
    Blocks::BloomCompositeUniforms bloom;

    TonemapShader()
        : TonemapShader(TonemapInput::Scene)
    {
    }

    explicit TonemapShader(TonemapInput inputToRead)
        : input(inputToRead)
    {
        hdrImage.sampling = {eacp::GPU::TextureFilter::Linear,
                             eacp::GPU::TextureAddressMode::Clamp};
        compile();
        setVertices(fullscreenTriangle);
    }

    void reflectMembers(eacp::GPU::ShaderVisitor& visitor) override
    {
        EACP_GPU_FIELDS(visitor, hdrImage, exposure)
        autoExposure.visit(visitor);
        grading.visit(visitor);
        lens.visit(visitor);

        if (input == TonemapInput::SceneWithBloom)
            bloom.visit(visitor);
    }

    void define() override
    {
        using namespace eacp::GPU;

        auto curve =
            Blocks::declareToneCurve(*this, Blocks::ToneCurve::KhronosNeutral);

        auto position = vertexInput(&FullscreenVertex::position);
        setPosition(float4(position, 0.f, 1.f));

        auto fragment = fragmentCoordinate();
        auto hdr = Blocks::loadThroughLens(*this, lens, hdrImage, fragment);

        if (input == TonemapInput::SceneWithBloom)
            hdr = Blocks::composeBloom(
                bloom, hdr, Blocks::bendThroughLens(lens, fragment));

        hdr = Blocks::applyVignette(lens, hdr, fragment);

        auto exposed =
            max(hdr * (exposure * Blocks::exposureOf(*this, autoExposure)), 0.f);

        auto mapped = Blocks::applyToneCurve(curve, exposed);
        auto isClampOnly = curve == static_cast<int>(Blocks::ToneCurve::None);
        auto encoded =
            select(isClampOnly, Blocks::Shading::srgbEncode(mapped), mapped);

        auto graded = Blocks::applyColourGrading(grading, encoded);
        setFragment(float4(Blocks::applyGrain(*this, lens, graded, fragment), 1.f));
    }

    const TonemapInput input;
};
} // namespace EACPModels::Render
