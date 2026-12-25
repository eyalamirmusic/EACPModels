#include "RenderTestHelpers.h"

#include <EACPModelsRender/EACPModelsRender.h>
#include <EACPModelsRender/Environment/AtmosphereBackgroundShaders.h>
#include <EACPModelsRender/Environment/IblShaders.h>
#include <EACPModelsRender/Environment/ProbeFaceShader.h>
#include <EACPModelsRender/Environment/SkyShader.h>
#include <EACPModelsRender/Shaders/GBufferShader.h>
#include <EACPModelsRender/PbrBinding.h>
#include <EACPModelsRender/Shaders/OverlayShader.h>
#include <EACPModelsRender/Shaders/PbrShader.h>
#include <EACPModelsRender/Shaders/PrecompiledVariants.h>
#include <EACPModelsRender/Shaders/ResolveExpandShader.h>
#include <EACPModelsRender/Shaders/ShadowCasterShader.h>
#include <EACPModelsRender/Shaders/TonemapShader.h>
#include <EACPModelsRender/Transmission/SceneColourKernels.h>
#include <EACPModelsRender/Water/WaterShaders.h>

#include <NanoTest/NanoTest.h>
#include <eacp/GPU/GPU.h>

using namespace nano;
using namespace EACPModels::Render;
using namespace eacp::GPU;
using RenderTestHelpers::hasDevice;

namespace
{
// Metal and Vulkan build one blob per shader and specialise it with any
// override values at load; D3D12, eacp's only backend on Windows, has a blob
// per set of values a shader set lists, and compiles any other set from
// source by design (everyListedVariantLoadsWithoutCompiling covers it there).
constexpr bool doesOneBlobTakeAnyOverrides()
{
#if defined(_WIN32)
    return false;
#else
    return true;
#endif
}

struct PreparedShader
{
    bool precompiled = false;
    bool valid = false;
};

template <typename Shader>
PreparedShader prepareShader(const OverrideValues& overrides = {})
{
    auto shader = Shader {};
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.depth = true;
    shader.prepare(descriptor, overrides);
    return {shader.isPrecompiled(overrides), shader.pipeline().isValid()};
}

template <typename Shader>
bool isPreparedPrecompiled()
{
    auto prepared = prepareShader<Shader>();
    return prepared.precompiled && prepared.valid;
}

PbrFeatures texturedLitFeatures()
{
    auto features = PbrFeatures {};
    features.baseColourTexture = true;
    features.metallicRoughnessTexture = true;
    features.normalTexture = true;
    features.occlusionTexture = true;
    features.emissiveTexture = true;
    features.specularEnvironment = true;
    features.shadows = true;
    return features;
}

PbrFeatures animatedInstancedFeatures()
{
    auto features = PbrFeatures {};
    features.baseColourTexture = true;
    features.encodeForDisplay = true;
    features.skinning = true;
    features.morphTargets = true;
    features.instances = true;
    return features;
}

PbrFeatures materialExtensionFeatures()
{
    auto features = texturedLitFeatures();
    features.specularExtension = true;
    features.clearcoat = true;
    features.transmission = true;
    features.volume = true;
    return features;
}

PbrFeatures unlitFeatures()
{
    auto features = PbrFeatures {};
    features.baseColourTexture = true;
    features.unlit = true;
    return features;
}

OverrideValues everyCasterFeature()
{
    auto overrides = OverrideValues {};
    overrides.set("hasBaseColourTexture", true);
    overrides.set("hasSkinning", true);
    overrides.set("hasMorphTargets", true);
    overrides.set("alphaMasked", true);
    overrides.set("hasInstances", true);
    return overrides;
}

auto tEveryShader = test("PrecompiledShaders/everyRendererShaderIsPrecompiled") = []
{
    if (!hasDevice())
        return;

    check(isPreparedPrecompiled<PbrShader>());
    check(isPreparedPrecompiled<ShadowCasterShader>());
    check(isPreparedPrecompiled<TonemapShader>());
    check(isPreparedPrecompiled<SkyShader>());
    check(isPreparedPrecompiled<AtmosphereBackgroundShader>());
    check(isPreparedPrecompiled<EquirectToCubeShader>());
    check(isPreparedPrecompiled<CubeDownsampleShader>());
    check(isPreparedPrecompiled<PrefilterShader>());
    check(isPreparedPrecompiled<BrdfLutShader>());
    check(isPreparedPrecompiled<ProbeFaceShader>());
    check(isPreparedPrecompiled<OverlayShader>());
    check(isPreparedPrecompiled<WaterShader>());
    check(isPreparedPrecompiled<WaterVolumeShader>());

    auto waterGBuffer = WaterGBufferShader {};
    waterGBuffer.prepare(EACPModels::Blocks::GBufferTargets::makePipeline());
    check(waterGBuffer.pipeline().isValid() && waterGBuffer.isPrecompiled({}));
};

template <typename Kernel>
bool isKernelPrecompiled()
{
    auto kernel = Kernel {};
    kernel.prepare();
    return kernel.isPrecompiled() && kernel.pipeline().isValid();
}

auto tKernels = test("PrecompiledShaders/sceneColourKernelsArePrecompiled") = []
{
    if (!hasDevice())
        return;

    check(isKernelPrecompiled<SceneColourBaseKernel>());
    check(isKernelPrecompiled<SceneColourReduceKernel>());
};

auto tPbrVariants = test("PrecompiledShaders/pbrVariantsSpecialiseOneBlob") = []
{
    if (!hasDevice() || !doesOneBlobTakeAnyOverrides())
        return;

    for (const auto& features: {texturedLitFeatures(),
                                animatedInstancedFeatures(),
                                materialExtensionFeatures(),
                                unlitFeatures()})
    {
        auto prepared = prepareShader<PbrShader>(features.overrides());
        check(prepared.precompiled);
        check(prepared.valid);
    }
};

auto tCasterVariants =
    test("PrecompiledShaders/shadowCasterVariantsSpecialiseOneBlob") = []
{
    if (!hasDevice() || !doesOneBlobTakeAnyOverrides())
        return;

    auto prepared = prepareShader<ShadowCasterShader>(everyCasterFeature());
    check(prepared.precompiled);
    check(prepared.valid);
};

template <typename Shader, typename Features>
int countPrecompiledVariants(const eacp::Vector<Features>& variants)
{
    auto precompiled = 0;
    auto shader = Shader {};
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.depth = true;
    shader.prepare(descriptor, {});

    if (!shader.pipeline().isValid())
        return precompiled;

    // Loads each variant's blob (D3D12) or resolves its values against the
    // one blob (Metal, Vulkan) without building a pipeline state per variant.
    for (const auto& features: variants)
        if (shader.isPrecompiled(features.overrides()))
            ++precompiled;

    return precompiled;
}

auto tListedVariants =
    test("PrecompiledShaders/everyListedVariantLoadsWithoutCompiling") = []
{
    if (!hasDevice())
        return;

    const auto pbr = precompiledPbrVariants();
    const auto casters = precompiledShadowCasterVariants();

    check(countPrecompiledVariants<PbrShader>(pbr) == pbr.size());
    check(countPrecompiledVariants<ShadowCasterShader>(casters) == casters.size());
};

auto tGBufferVariants =
    test("PrecompiledShaders/everyGBufferVariantLoadsWithoutCompiling") = []
{
    if (!hasDevice())
        return;

    auto variants = precompiledGBufferVariants();
    variants.add(GBufferFeatures {});

    for (const auto& features: variants)
    {
        auto shader = GBufferShader {};
        shader.prepare(EACPModels::Blocks::GBufferTargets::makePipeline(),
                       features.overrides());
        check(shader.pipeline().isValid());
        check(shader.isPrecompiled(features.overrides()));
    }
};

auto tTonemapCurves =
    test("PrecompiledShaders/everyTonemapperLoadsWithoutCompiling") = []
{
    if (!hasDevice())
        return;

    for (auto input: {TonemapInput::Scene, TonemapInput::SceneWithBloom})
    {
        for (auto tonemapper: listAllTonemappers())
        {
            auto overrides = makeTonemapOverrides(tonemapper);
            auto shader = TonemapShader {input};
            auto descriptor = RenderPipelineDescriptor {};
            descriptor.colorFormat = PixelFormat::BGRA8Unorm;
            descriptor.depth = false;
            shader.prepare(descriptor, overrides);

            check(shader.pipeline().isValid(), tonemapperName(tonemapper));
            check(shader.isPrecompiled(overrides), tonemapperName(tonemapper));
        }
    }
};

auto tAntialiasingShaders =
    test("PrecompiledShaders/perSampleShadingAndResolveExpandArePrecompiled") = []
{
    if (!hasDevice())
        return;

    check(isPreparedPrecompiled<ResolveExpandShader>());

    if (!Device::shared().supportsSampleCount(4)
        || !Device::shared().supportsSampleRateShading())
        return;

    auto shader = PbrShader {PbrShadingRate::PerSample};
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.sampleCount = 4;
    descriptor.depth = true;
    shader.prepare(descriptor);

    check(shader.pipeline().isValid());
    check(shader.isPrecompiled({}));

    for (const auto& features: precompiledPerSamplePbrVariants())
        check(shader.isPrecompiled(features.overrides()));
};

void checkListedOnce(const eacp::Vector<PbrFeatures>& variants)
{
    for (int index = 0; index < variants.size(); ++index)
    {
        check(variants[index] != PbrFeatures {}, "the defaults are always compiled");

        for (int other = index + 1; other < variants.size(); ++other)
            check(variants[index] != variants[other]);
    }
}

auto tListedOnce = test("PrecompiledShaders/eachVariantIsListedOnce") = []
{
    checkListedOnce(precompiledPbrVariants());
    checkListedOnce(precompiledPerSamplePbrVariants());
};
} // namespace
