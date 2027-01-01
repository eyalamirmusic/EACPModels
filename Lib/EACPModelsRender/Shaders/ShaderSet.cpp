#include "../Environment/AtmosphereBackgroundShaders.h"
#include "../Environment/IblShaders.h"
#include "../Environment/ProbeFaceShader.h"
#include "../Environment/SkyShader.h"
#include "../Transmission/SceneColourKernels.h"
#include "../Water/WaterLensShader.h"
#include "GBufferShader.h"
#include "OverlayShader.h"
#include "PbrShader.h"
#include "PrecompiledVariants.h"
#include "ResolveExpandShader.h"
#include "ShadowCasterShader.h"
#include "SkinCompositeShader.h"
#include "TonemapShader.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

// Every shader the renderer draws with, compiled at build time into
// eacp-models-render-shaders, not the library. Each class is compiled at
// its defaults; its feature flags are override constants, so one Metal or
// SPIR-V blob serves every variant, specialised when its pipeline is built.
// D3D12 has no specialisation, so the variants the renderer draws with are
// listed (PrecompiledVariants.h) and each gets blobs of its own.
EACP_SHADER_SET()
{
    using namespace EACPModels::Render;

    visitWithOverrides<PbrShader>(overridesOf(precompiledPbrVariants()));
    visitWithOverrides(PbrShader(PbrShadingRate::PerSample).graph(),
                       overridesOf(precompiledPerSamplePbrVariants()));
    visitWithOverrides(
        PbrShader(PbrShadingRate::PerPixel, PbrOutput::SkinLayers).graph(),
        overridesOf(precompiledSkinLayerVariants(), PbrOutput::SkinLayers));
    visit<SkinCompositeShader>();
    visitWithOverrides<ShadowCasterShader>(
        overridesOf(precompiledShadowCasterVariants()));
    visitWithOverrides<GBufferShader>(overridesOf(precompiledGBufferVariants()));
    visitWithOverrides<TonemapShader>(precompiledTonemapVariants());
    visitWithOverrides(TonemapShader(TonemapInput::SceneWithBloom).graph(),
                       precompiledTonemapVariants());
    visit<SkyShader, AtmosphereBackgroundShader, SkyMotionShader>();
    visit<EquirectToCubeShader,
          CubeDownsampleShader,
          PrefilterShader,
          BrdfLutShader,
          ProbeFaceShader>();
    visit<OverlayShader>();
    visit<ResolveExpandShader>();
    visit<SceneColourBaseKernel, SceneColourReduceKernel>();
    visit<WaterGBufferShader, WaterShader, WaterVolumeShader, WaterLensShader>();
}
