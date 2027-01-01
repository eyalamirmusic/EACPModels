#include "../Bloom/BloomComposite.h"
#include "../Blur/MotionBlurPrograms.h"
#include "../Effects/CircuitWorldProgram.h"
#include "../Effects/EffectPrograms.h"
#include "../Exposure/ExposurePrograms.h"
#include "../Focus/DepthOfFieldPrograms.h"
#include "../GBuffer/DepthPrimingProgram.h"
#include "../Lens/LensStreakProgram.h"
#include "../Marks/SurfaceMarkProgram.h"
#include "../Occlusion/ScreenOcclusionKernels.h"
#include "../Particles/ParticleKernel.h"
#include "../Particles/ParticleProgram.h"
#include "../Particles/ParticlePrograms.h"
#include "../Present/UpscaleProgram.h"
#include "../Program/BlockVariants.h"
#include "../Shadows/ShadowCasters.h"
#include "../Skin/SkinDiffusionProgram.h"
#include "../Sky/AtmosphereSkyProgram.h"
#include "../Sky/GradientSkyProgram.h"
#include "../Temporal/TemporalResolveProgram.h"
#include "../Temporal/TemporalSharpenProgram.h"
#include "../Trace/CameraRays.h"
#include "../Trace/GlobalIllumination.h"
#include "../Trace/HitShading.h"
#include "../Trace/RayQueryTraceKernels.h"
#include "../Trace/SurfaceRays.h"
#include "../Trace/TraceComposite.h"
#include "../Trace/TraceDenoiser.h"
#include "../Trace/TraceResolve.h"
#include "../Trace/TraceSurfaces.h"
#include "../Volumetrics/LightShaftPrograms.h"
#include "../Water/CausticKernels.h"
#include "../Water/RippleKernels.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

// The programs this library owns, compiled at build time into
// eacp-models-blocks-shaders: a caster per vertex layout, the bloom
// filters, the temporal resolve, the auto-exposure passes, the particles, the
// trace, ripple and caustic kernels, and the skies and the bloom composite
// under every tone curve (one blob on Metal and SPIR-V, one each on D3D12).
// A game's own programs, composed from the shading functions, go in the
// game's shader set, listed with makeBlockVariants.
EACP_SHADER_SET()
{
    using namespace EACPModels::Blocks;

    visit<ShadowCasterProgram<PositionNormalVertex>,
          ShadowCasterProgram<PackedPositionNormalVertex>,
          ShadowCasterProgram<PositionNormalColourVertex>,
          ShadowCasterProgram<PositionNormalUvVertex>>();
    visitWithOverrides<GradientSkyProgram>(
        makeBlockVariants({}, listAllToneCurves()));
    visitWithOverrides<AtmosphereSkyProgram>(
        makeBlockVariants({}, listAllToneCurves()));
    visit<BloomDownsampleProgram, BloomUpsampleProgram, LensStreakProgram>();
    visitWithOverrides<BloomCompositeProgram>(
        makeBlockVariants({}, listAllToneCurves()));
    visit<DepthPrimingProgram>();
    visit<TemporalResolveProgram, TemporalSharpenProgram>();
    visit<LuminanceMeasureProgram, LuminanceReduceProgram, ExposureAdaptProgram>();
    visit<CameraRayKernel, RayQueryClosestHitKernel, RayQueryAnyHitKernel>();
    visit<TemporalAccumulationKernel, AtrousKernel, SignalToTextureKernel>();
    visit<TraceCompositeKernel>();
    visit<GBufferSurfaceKernel, GBufferOverlaySurfaceKernel, HitSurfaceKernel>();
    visit<OcclusionRayKernel, ShadowRayKernel, ReflectionRayKernel>();
    visit<GlobalIlluminationRayKernel,
          GlobalIlluminationShadingKernel,
          GlobalIlluminationResolveKernel>();
    visit<ReflectionShadingKernel>();
    visit<VisibilityResolveKernel,
          RadianceResolveKernel,
          TraceUpsampleKernel,
          TracedLightingComposeKernel>();
    visit<ScreenOcclusionKernel,
          ScreenOcclusionBlurKernel,
          ScreenOcclusionComposeKernel>();
    visit<LightShaftMarchProgram, LightShaftCompositeProgram>();
    visit<DepthOfFieldProgram>();
    visit<MotionBlurRowProgram, MotionBlurTileProgram, MotionBlurProgram>();
    visit<SkinDiffusionProgram>();
    visit<EmissiveParticleProgram, LitParticleProgram>();
    visit<UpscaleProgram>();
    visit<RipplePotentialKernel, RippleDisturbKernel, RippleStepKernel>();
    visit<CausticClearKernel, CausticPhotonKernel, CausticResolveKernel>();
    visit<ParticleKernel, ParticleProgram>();
    visit<WaterfallSheetProgram, WaterfallFoamProgram>();
    visit<FlameProgram, LightningBoltProgram, CircuitWorldProgram>();
    visit<SurfaceMarkProgram>();
}
