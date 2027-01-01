#pragma once

#include "Culling/InstanceCuller.h"
#include "Deformation.h"
#include "Environment/AtmosphereBackground.h"
#include "Environment/AtmosphereLighting.h"
#include "Environment/EnvironmentLighting.h"
#include "Environment/ReflectionProbe.h"
#include "Environment/SkyRenderer.h"
#include "GpuModel.h"
#include "OrbitCamera.h"
#include "PbrBinding.h"
#include "PbrEnvironment.h"
#include "Shadows/ShadowRenderer.h"
#include "Shadows/ShadowSettings.h"
#include "Skin/SkinLayers.h"
#include "Tonemap.h"
#include "Tracing/TracingSwitch.h"
#include "Transmission/SceneColour.h"
#include "Water/WaterRenderer.h"
#include "Water/WaterSurface.h"

#include <EACPModels/Lighting/ShadingTables.h>
#include <EACPModels/Scene/SceneCamera.h>
#include <EACPModelsBlocks/Bloom/Bloom.h>
#include <EACPModelsBlocks/Blur/MotionBlur.h>
#include <EACPModelsBlocks/Effects/SceneEffect.h>
#include <EACPModelsBlocks/Exposure/AutoExposure.h>
#include <EACPModelsBlocks/Focus/DepthOfField.h>
#include <EACPModelsBlocks/GBuffer/DepthPriming.h>
#include <EACPModelsBlocks/GBuffer/GBufferTargets.h>
#include <EACPModelsBlocks/Grading/ColourGrading.h>
#include <EACPModelsBlocks/Lens/LensSettings.h>
#include <EACPModelsBlocks/Marks/SurfaceMarks.h>
#include <EACPModelsBlocks/Occlusion/ScreenOcclusion.h>
#include <EACPModelsBlocks/Particles/ParticleSystem.h>
#include <EACPModelsBlocks/Particles/Particles.h>
#include <EACPModelsBlocks/Shading/Haze.h>
#include <EACPModelsBlocks/Shading/RainOnGlass.h>
#include <EACPModelsBlocks/Shading/Wetness.h>
#include <EACPModelsBlocks/Temporal/TemporalAntialiasing.h>
#include <EACPModelsBlocks/Temporal/TemporalUpscaling.h>
#include <EACPModelsBlocks/Wind/Wind.h>
#include <EACPModelsBlocks/Trace/TracedLighting.h>
#include <EACPModelsBlocks/Volumetrics/LightShafts.h>
#include <EACPModelsBlocks/Water/Water.h>
#include <EACPModelsBlocks/Water/WaterCaustics.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Graphics.h>

#include <array>
#include <optional>
#include <string>

namespace EACPModels::Render
{
namespace Graphics = eacp::Graphics;

class PosedTraceInstances;
struct TonemapShader;
struct ResolveExpandShader;
struct GBufferShader;

struct RenderOptions
{
    bool unlit = false;

    // Leaves the primitives and instances outside the camera's view out of
    // the scene and G-buffer passes (SceneDraws counts them). Skinned and
    // morphed primitives are always drawn. Ray tracing sees the whole scene,
    // and each shadow map is culled to its own volume
    // (ShadowSettings::cullCasters). What has shrunk to nothing (isVanished)
    // is left out of all of these passes and counted, culling or not.
    bool frustumCulling = true;

    // With frustumCulling, draws each primitive and instance at the coarsest
    // of the levels of detail its GpuModel was uploaded with
    // (UploadSettings::coarserDetailShares) that strays from the finest by no
    // more than this many of the scene's pixels; 0 draws the finest.
    float detailPixelError = 1.f;

    // Linear HDR radiance behind the model when the sky is hidden.
    Graphics::Color clearColor {0.040f, 0.042f, 0.046f, 1.0f};

    float exposure = 1.f;
    Tonemapper tonemapper = Tonemapper::KhronosPbrNeutral;
    int sampleCount = 4;

    // The sample count of the frame's own target, which the tonemap pass
    // draws into: the view's GPUView::sampleCount(). The scene is already
    // antialiased in the HDR target, so a view the renderer draws is best
    // made single-sampled (GPUView::setSampleCount(1)).
    int targetSampleCount = 1;

    // With sampleCount above 1, shades every covered sample instead of once
    // per pixel (PbrShadingRate::PerSample): highlights and detail inside a
    // pixel, along a tube a pixel wide, antialias as supersampling would, at
    // the cost of running the fragment stage sampleCount times as often.
    // Ignored where the device cannot shade per sample.
    bool sampleShading = false;

    // With sampleCount above 1, stores the scene for a luma-weighted resolve
    // (compressForResolve) and expands it before the tonemap, so edges
    // against bright highlights and emissives resolve as smoothly as dim
    // ones; costs one full-screen pass. Blended draws blend the stored
    // values, which is exact for dim ones and close for bright ones. Not
    // while bloom is on: the weighted average keeps what an edge pixel
    // shows, not the light in it, so a flame a few pixels wide would lose
    // most of its halo.
    bool lumaWeightedResolve = true;

    // Widens the roughness where the normal turns within a pixel, so curved
    // glossy metal sparkles less, which per-pixel shading cannot fix by
    // itself (SpecularAntialiasing). Off by default: it trades the sparkle
    // for broader, brighter highlights than the surface has.
    SpecularAntialiasing specularAntialiasing = SpecularAntialiasing::off();

    // Returns the light GGX's single scattering loses between microfacets,
    // which a rough metal otherwise looks too dark for (Fdez-Aguera's
    // energy compensation). Off by default, which keeps the single-scatter
    // look the goldens were drawn with.
    bool multiscatterSpecular = false;

    // How many of the scene's units make a metre: 1 as glTF has it, 100 for a
    // scene in centimetres. It sizes what a material gives in metres, such as
    // how far skin spreads light. A node's or an instance's scale needs no
    // change here.
    float worldUnitsPerMetre = 1.f;

    // Hair (SurfaceModel::Hair) without its second, coloured highlight and with
    // a coarser shadow of its own, for phones and the web. Unset, it goes by
    // qualityForThisDevice().
    std::optional<bool> reducedHair;

    // Hashed hair (HairAlpha::Hashed) is cut out by its plain cutoff while eacp's
    // compute upscaler runs, whose short history leaves the hash's dots in the
    // picture; the platform's own upscaler averages them. Unset, it goes by
    // qualityForThisDevice(): on at Reduced.
    std::optional<bool> plainHairUnderFallbackUpscaler;

    // Light spreads under opaque skin (SurfaceModel::Skin) in screen space, as
    // wide as its scatter radius, in place of wrapping around its curves: softer
    // shadow edges, with the pores and the shine as sharp as before. It needs a
    // single-sampled scene, as temporal antialiasing and upscaling draw; with
    // MSAA the light wraps. Unset, it goes by qualityForThisDevice().
    std::optional<bool> skinDiffusion;

    // Parallax occlusion mapping for the materials with a height map
    // (EACP_materials_height), in the scene and the G-buffer; off draws
    // them flat, through the variants without it.
    bool parallax = true;

    // The environment as the background (true) or the clear colour (false).
    bool showSky = false;

    // Scales the environment's diffuse, specular and sky light; 0 turns the
    // image-based lighting off and leaves the punctual lights alone.
    float environmentIntensity = 1.f;

    // Reflects the probe Renderer::setReflectionProbe asked for. Off, surfaces
    // reflect the environment, and the probe is kept but not captured.
    bool reflectionProbe = true;

    // 0 shows the sky sharp; up to 1 blurs it through the prefiltered levels.
    float skyBlur = 0.f;

    // Shadow maps for the lights that cast them; off by default.
    ShadowSettings shadows;

    // The blocks' physically based bloom, added to the HDR target before
    // the tonemap; off by default (bloom.enabled), and free while off.
    Blocks::BloomSettings bloom;

    // The blocks' temporal antialiasing: the scene is drawn through a
    // jittered projection and blended with its history, reprojected through
    // the G-buffer's motion, before bloom and the tonemap. Off by default.
    // It works beside MSAA, but replaces most of what MSAA is for, so a view
    // using it is best drawn with sampleCount 1. It needs frames drawn one
    // after another: a cut calls Renderer::resetTemporalHistory().
    Blocks::TemporalSettings temporalAntialiasing;

    // The share of each output side the scene is drawn at (clamped by
    // Blocks::clampRenderScale). Below 1 the G-buffer, tracing, scene and
    // light shafts are drawn at the smaller input size through a jittered
    // projection and rebuilt at the output's by the blocks' temporal
    // upscaling (the platform's upscaler where there is one) in place of
    // temporal antialiasing and MSAA (sampleCount counts again at scale 1);
    // depth of field, exposure, bloom and the tonemap then run at the output
    // size.
    float renderScale = 1.f;

    // The upscaler's settings; upscaling.enabled turns it on at a render
    // scale of 1 too, as antialiasing. Its colour format is the HDR
    // target's, whatever is set here.
    Blocks::UpscalingSettings upscaling;

    bool upscales() const
    {
        return upscaling.enabled
               || Blocks::clampRenderScale(renderScale) < Blocks::maximumRenderScale;
    }

    // Draws the thin G-buffer prepass (Renderer::gBuffer()) even without
    // temporal antialiasing, which turns it on by itself.
    bool gBuffer = false;

    // With a G-buffer and a single-sampled scene, starts the scene pass from
    // the G-buffer's depth (Blocks::DepthPriming), so each pixel is shaded
    // once however many surfaces overlap in it. The picture is the same.
    bool primeSceneDepth = true;

    // Fades every point and spot light out (KHR_lights_punctual's range
    // window) where it falls to this illuminance, in lux, and skips it past
    // that, which a scene of many lights without a range needs: each pixel
    // then shades only those near it. 0 leaves the lights as they are, and
    // rect and directional lights always are.
    float lightCutoff = 0.f;

    // The blocks' auto-exposure, measured from the scene after temporal
    // antialiasing and before bloom; `exposure` above then scales what it
    // chooses, as an exposure compensation. Off by default.
    Blocks::AutoExposureSettings autoExposure;

    // The blocks' colour grading of the display colour, after the tone curve.
    // Off by default.
    Blocks::ColourGradingSettings colourGrading;

    // The blocks' camera lens: distortion, chromatic aberration and a
    // vignette on the HDR scene as the tonemap reads it, a star of streaks in
    // the bloom (which has to be on), and film grain on the display colour,
    // animated by timeSeconds. Off by default.
    Blocks::LensSettings lens;

    // Ray-traced lighting (Blocks::TracedLighting), traced from the G-buffer
    // (which any of these turns on) against the model's trace geometry and
    // read by the scene's shading: reflections replace the environment's
    // where a surface is smoother than the tier's roughness cutoff, shadows
    // replace the maps' for up to three lights (rect lights first, which
    // have no map) with soft shadows from their size, occlusion darkens the
    // ambient light, and global illumination (where the tier traces it)
    // replaces the environment's diffuse light, and the occlusion of it, with
    // one bounce off the surfaces around. All off by default.
    bool rtReflections = false;
    bool rtShadows = false;
    bool rtAo = false;
    bool rtGlobalIllumination = false;

    // Ambient occlusion from the G-buffer (which it turns on), at half its
    // size and with no ray tracing: it sees skinned characters as they are
    // posed, which rtAo does not. It darkens the ambient light as rtAo does,
    // and direct light where surfaces touch if contactOnDirectLight is set,
    // and gives way to any ray-traced lighting. Off by default.
    Blocks::ScreenOcclusionSettings screenOcclusion;

    // How much tracing: the platform's tier unless a game picks its own.
    Blocks::RayTracingTier rayTracingTier = Blocks::chooseRayTracingTier();

    // How far ray-traced occlusion reaches, in world units.
    float rtAoRadius = 1.f;

    // How far away a surface may be and still bounce light, in world units
    // (past it rays see the environment, so indoors it should span the
    // room), and the brightest one ray may be, 0 for no limit.
    float rtGlobalIlluminationReach = 20.f;
    float rtGlobalIlluminationClamp = 10.f;

    // The blocks' volumetric light shafts, marched against the shadow maps
    // (so best with shadows on) for the first directional and first spot
    // light, added to the scene before temporal antialiasing. Off by
    // default.
    Blocks::LightShaftSettings lightShafts;

    // The blocks' exponential height fog (Blocks::Haze) over the scene, its
    // glass and blended surfaces and the sky, in the scene's own shading
    // through uniforms; light shafts add over it. With sunFromLight its sun
    // glow faces the first directional light. Off by default.
    Blocks::FogSettings fog;

    // The blocks' depth of field, after temporal antialiasing and before
    // auto-exposure and bloom. Off by default.
    Blocks::DepthOfFieldSettings depthOfField;

    // The blocks' camera and object motion blur, along the G-buffer's
    // motion, after depth of field and before auto-exposure and bloom. Off
    // by default.
    Blocks::MotionBlurSettings motionBlur;

    // The blocks' procedural rain on every transmissive material's glass,
    // bending what it refracts and reflects, animated by timeSeconds. Off by
    // default.
    Blocks::RainOnGlass rainOnGlass;

    // The blocks' rippling water:its waves and rings tilt the normal of the
    // surfaces drawn with waterMaterials, and it casts caustics from the
    // punctual lights (not rect ones, and only direct light) onto every
    // other surface below its level and inside its rectangle, animated by
    // timeSeconds. Off by default.
    Blocks::WaterSettings water;

    // GpuModel::materials' indices, which are the Model's
    // (findMaterialIndex finds one by name).
    Vector<int> waterMaterials;

    // The blocks' fireflies, pollen and dust motes, moved by timeSeconds.
    // Lit fields scatter the model's lights (the first directional one
    // through its cascades, with shadows on) and the environment's mean
    // light. With a G-buffer they are drawn after temporal antialiasing or
    // upscaling, at the output's size, soft against the scene's depth and
    // seen through thin clear glass; without one, last in the scene's pass
    // behind its depth test, which turns lumaWeightedResolve off. They come
    // after depth of field, each spread by its own circle of confusion, and
    // before motion blur, exposure and bloom. render() only; drawScene()
    // leaves them out.
    Vector<Blocks::ParticleField> particles;

    // A rectangle of water over the scene (WaterSurface), drawn between what
    // is opaque and the glass by render() alone, not drawScene, for a pool
    // the model has no surface for; `water` above ripples one it has. It
    // turns the G-buffer on. Glass under the water is hidden by it. Off by
    // default.
    WaterSurface waterSurface;

    // The wind through the materials letSway names, alike in the scene, its
    // shadows and its motion, animated by timeSeconds. Off by default.
    Blocks::Wind wind;

    // Simulated particles to draw in the scene (`particles` above are worked
    // out from the time alone), the caller's: it calls simulate() on
    // them before render(), which prepares and draws them over the finished
    // scene, lit by the first directional light, the first few point lights
    // and the environment. They turn the G-buffer on, whose depth hides them
    // behind the scene and, from either side, behind the water's surface.
    // They are drawn after temporal antialiasing or upscaling, at the output
    // size, so rain leaves no trail, and before depth of field, exposure and
    // bloom. Not drawn by drawScene. Null for none.
    Blocks::ParticleSystem* particleSystem = nullptr;

    // Falling water, flames and lightning (Blocks::SceneEffect), the caller's,
    // drawn in this order where and as particleSystem is, and under it.
    // Their time is timeSeconds unless effectSeconds is set. Null ones are
    // skipped.
    Vector<Blocks::SceneEffect*> effects;
    std::optional<float> effectSeconds;

    bool drawsOverScene() const
    {
        return particleSystem != nullptr || !effects.empty();
    }

    // Marks laid on the scene's solid surfaces (Blocks::SurfaceMarks), the
    // caller's, drawn right after them and before the sky, glass and what is
    // blended: they darken whatever is lit there. The caller sets their time.
    // Null for none.
    Blocks::SurfaceMarks* surfaceMarks = nullptr;

    // Rain on every lit surface but glass (Blocks::Wetness): dark, shining
    // stone and puddles, dry under wetness.shelter. Ray-traced reflections
    // show in the puddles. The materials letSway names, being leaves, get half
    // as wet and hold no puddles. Off by default.
    Blocks::Wetness wetness;

    // The scene's clock, which animates the rain, the puddles' rings, both
    // waters, the wind, the particles and the lens's grain; 0 keeps a frame
    // the same every time it is drawn.
    float timeSeconds = 0.f;

    bool anyRayTracing() const
    {
        return rtReflections || rtShadows || rtAo || rtGlobalIllumination;
    }

    // What these options ask of Blocks::TracedLighting, before the tier
    // leaves anything out (Blocks::tracedSettingsWithinTier).
    Blocks::TracedLightingSettings tracedLightingSettings() const;
};

// The scene pass's draw calls and the instances they drew: an instanced node
// costs one draw per primitive per handedness, except for blended primitives,
// which draw once per instance so they can be sorted. transmissiveDraws are
// the opaque and masked draws with KHR_materials_transmission, and
// sceneColourCopied says whether they saw the opaque scene through a copy of
// it (render() makes one when there are any) rather than the environment.
// transmissionLayers counts the copies made, one per layer (see Renderer).
// culledDraws and culledInstances are what RenderOptions::frustumCulling left
// out: added to draws and instances they give the counts without it.
struct SceneDraws
{
    int draws = 0;
    int instances = 0;
    int culledDraws = 0;
    int culledInstances = 0;
    int transmissiveDraws = 0;
    int transmissionLayers = 0;
    bool sceneColourCopied = false;

    // What went into the shadow maps before it, which ShadowSettings cull on
    // their own and keep between frames.
    ShadowDraws shadows;
};

// The most scene copies transmissive draws are layered over.
inline constexpr int maxTransmissionLayers = 3;

// How a program the renderer prepared loaded: from the build's precompiled
// shaders for the override values it was prepared with, or compiled from
// source. variant names the overrides set to anything but zero or false.
struct ProgramPrecompilation
{
    std::string program;
    std::string variant;
    bool precompiled = false;
};

// The display colour the clear colour ends up as after exposure, the
// tonemapper and the sRGB encode.
Graphics::Color displayedBackground(const RenderOptions& options);

// Forward PBR into an RGBA16Float target (MSAA when asked for and supported,
// shaded per sample with options.sampleShading and resolved luma-weighted
// with options.lumaWeightedResolve), then a tonemap pass into the drawable:
// opaque + masked front to back, the sky, blended back to front. With
// options.bloom on, the blocks' Bloom chain is drawn from the resolved target
// between the two, and the tonemap adds it.
//
// With transmissive draws (KHR_materials_transmission) the scene pass is two,
// as in glTF-Sample-Viewer: the opaque and masked draws without transmission
// and the sky, then, after a SceneColourPyramid copy of that, the
// transmissive draws (which sample the copy) and the blended ones, on the
// same colour and depth. Transmissive draws go back to front in layers (the
// blocks' overlapLayers over their screen rectangles): one behind a nearer
// one it overlaps draws a layer earlier, and each layer after the first sees
// a fresh copy holding the layers before it, up to maxTransmissionLayers
// copies. Without overlapping transmissive draws there is one copy. A layer
// with nothing in view makes no copy and no pass, and with no transmissive
// draw in view the scene is one pass again.
//
// With options.waterSurface on, it is drawn over a copy of its own after the
// opaque draws and the sky, and before the transmissive and blended ones.
struct Renderer
{
    static constexpr auto hdrFormat = GPU::TextureFormat::RGBA16Float;

    Renderer();
    ~Renderer();
    Renderer(Renderer&&) noexcept;
    Renderer& operator=(Renderer&&) noexcept;

    // The image-based lighting and sky. Until one is set, the renderer makes
    // EnvironmentLighting::neutral() on first use. render() bakes it.
    void setEnvironment(EnvironmentLighting environmentToUse);
    EnvironmentLighting& environment();
    bool hasEnvironment() const;

    // Lights the scene from a live atmosphere in place of environment(), and
    // draws it as the sky with options.showSky: call it before every render()
    // the atmosphere changed for. AtmosphereLighting says how the work is
    // spread; its lights are KeyLight's to put on the model. After a jump in
    // time setAtmosphereNow() finishes at once, and resetTemporalHistory()
    // keeps the old light out of the new. options.skyBlur does not apply.
    void setAtmosphere(const Blocks::Atmosphere& atmosphere);
    void setAtmosphereNow(const Blocks::Atmosphere& atmosphere);
    void clearAtmosphere();

    // Sizes and sample counts for setAtmosphere, before its first call: a
    // phone may want a smaller cube.
    void setAtmosphereSettings(const AtmosphereLightingSettings& settings);

    // Null without an atmosphere.
    const AtmosphereLighting* atmosphereLighting() const;

    // Captures the scene around a point into a ReflectionProbe, in the next
    // render(): once, then again only after other settings, another upload of
    // the model, a rebuilt GPU device or recaptureReflectionProbe(), which is
    // for lights, an environment or a scene that changed. The capture is the
    // ordinary scene pass, shadows included, without the jitter, ray tracing,
    // water surface, particles and post effects. One first needed after a wait
    // for ray tracing to go off (setWaitsForRayTracing) is made during it
    // instead, a face or a prefiltered level a frame.
    void setReflectionProbe(const ReflectionProbeSettings& settings);
    void clearReflectionProbe();
    void recaptureReflectionProbe();

    // Null without a probe, before its first capture and during one. Until
    // then, and in the capture itself, surfaces reflect the environment; after
    // it, the probe, its lookups projected onto roomBounds (LocalLighting).
    const ReflectionProbe* reflectionProbe() const;

    // Whether options that turn ray tracing on or off show from the render()
    // they are first given to, or, after a wait of frames drawn as before,
    // once the pipelines they need are built in the background. The reflection
    // probe, sampleCount, sampleShading and temporal antialiasing wait too, as
    // a game may change them with it. By default it waits only where pipelines
    // can be built that way (the web).
    void setWaitsForRayTracing(bool waits);

    // Whether the next render() with these options draws ray tracing.
    bool drawsRayTracing(const RenderOptions& options) const;

    // deformation is this frame's skin palettes, morph weights and node
    // matrices (see ModelDeformation); empty renders the rest pose.
    // With options.shadows on, the shadow maps are drawn first.
    void render(GPU::Frame& frame,
                const GpuModel& model,
                const SceneCamera& camera,
                const RenderOptions& options = {},
                const ModelDeformation& deformation = {});

    void render(GPU::Frame& frame,
                const GpuModel& model,
                const OrbitCamera& camera,
                const RenderOptions& options = {},
                const ModelDeformation& deformation = {});

    // Draws into a pass already open on a target with depth: the HDR target
    // render() makes, or a caller's own. Uses the environment only once it is
    // baked (render() bakes it), else a grey SH-only ambient, and the shadow
    // maps only when render() drew them this frame. Everything is drawn in
    // the one pass, so transmissive surfaces see the environment rather than
    // the scene behind them.
    void drawScene(GPU::RenderPass& pass,
                   const GpuModel& model,
                   const SceneCamera& camera,
                   GPU::PixelFormat colorFormat,
                   int sampleCount,
                   const RenderOptions& options = {},
                   const ModelDeformation& deformation = {});

    void drawScene(GPU::RenderPass& pass,
                   const GpuModel& model,
                   const OrbitCamera& camera,
                   GPU::PixelFormat colorFormat,
                   int sampleCount,
                   const RenderOptions& options = {},
                   const ModelDeformation& deformation = {});

    // The scene's HDR target. Multisampled with options.lumaWeightedResolve,
    // it holds the values compressForResolve stored, which render() expands
    // into a target of its own before the tonemap.
    const GPU::Texture* hdrTarget() const;
    int hdrSampleCount() const;

    // What the last render() drew into the shadow maps.
    const ShadowFrame& shadowFrame() const;

    // What the last drawScene() submitted, or both of render()'s scene
    // passes.
    const SceneDraws& lastSceneDraws() const;

    // The copy of the opaque scene the last render() made for transmission.
    const SceneColourPyramid& sceneColour() const;

    // The bloom chain the last render() drew; no result with bloom off.
    const Blocks::Bloom& bloom() const;

    // The thin G-buffer the last render() drew before the scene, with
    // options.gBuffer or temporal antialiasing on (GBufferShader): world
    // normal and roughness, and motion and view depth, at the HDR target's
    // size. Not valid while neither is on.
    const Blocks::GBufferTargets& gBuffer() const;

    // The temporal antialiasing the last render() resolved; no result while
    // it is off.
    const Blocks::TemporalAntialiasing& temporalAntialiasing() const;

    // The temporal upscaling the last render() ran; no result while
    // RenderOptions::upscales() is false.
    const Blocks::TemporalUpscaling& temporalUpscaling() const;

    // The auto-exposure the last render() measured; no result while it is off.
    const Blocks::AutoExposure& autoExposure() const;

    // Every scene, G-buffer, shadow and tonemap pipeline prepared so far, one
    // entry each: what an app's self-check reads to see that the variants it draws
    // with came precompiled where the build has eacp-models-render-shaders.
    Vector<ProgramPrecompilation> describePrecompilation() const;

    // The ray-traced lighting the last render() traced; no result while
    // RenderOptions' rt options are off.
    const Blocks::TracedLighting& tracedLighting() const;

    // The last render()'s screen-space occlusion; no result while
    // RenderOptions::screenOcclusion is off or gave way to traced lighting.
    const Blocks::ScreenOcclusion& screenOcclusion() const;

    // The light shafts, depth of field and motion blur the last render()
    // drew.
    const Blocks::LightShafts& lightShafts() const;
    const Blocks::DepthOfField& depthOfField() const;
    const Blocks::MotionBlur& motionBlur() const;

    // Forgets the previous frames: the next render() shows its own frame
    // alone, with no motion, and takes the exposure it measures as it is.
    // render() does this by itself when the model or the size changes.
    void resetTemporalHistory();

private:
    enum class ScenePart
    {
        everything,
        beforeCopy,
        afterCopy,

        // The skin whose light spreads, alone, into SkinLayers' targets.
        skinLayers
    };

    // inSteps, one a frame, for a probe that no frame reflects yet.
    enum class ProbeCapture
    {
        atOnce,
        inSteps
    };

    struct PipelineKey
    {
        GPU::PixelFormat colorFormat = GPU::PixelFormat::RGBA16Float;
        int sampleCount = 1;
        GPU::PrimitiveTopology topology = GPU::PrimitiveTopology::Triangles;
        GPU::CullMode cullMode = GPU::CullMode::Back;
        GPU::Winding frontFace = GPU::Winding::CounterClockwise;
        GPU::BlendMode blendMode = GPU::BlendMode::None;
        bool depthWrite = true;
        PbrShadingRate shadingRate = PbrShadingRate::PerPixel;
        PbrOutput output = PbrOutput::Colour;
        PbrFeatures features;

        bool operator==(const PipelineKey&) const = default;
    };

    struct PipelineEntry
    {
        PipelineKey key;
        OwningPointer<PbrShader> shader;
    };

    struct HdrTargetKey
    {
        int width = 0;
        int height = 0;
        int sampleCount = 1;
        Vec4 clearColor;

        bool operator==(const HdrTargetKey&) const = default;
    };

    struct TonemapKey
    {
        GPU::PixelFormat colorFormat = GPU::PixelFormat::BGRA8Unorm;
        int sampleCount = 1;
        Tonemapper tonemapper = Tonemapper::KhronosPbrNeutral;
        bool withBloom = false;

        bool operator==(const TonemapKey&) const = default;
    };

    struct GBufferKey
    {
        GPU::PrimitiveTopology topology = GPU::PrimitiveTopology::Triangles;
        GPU::CullMode cullMode = GPU::CullMode::Back;
        GPU::Winding frontFace = GPU::Winding::CounterClockwise;
        GBufferFeatures features;

        bool operator==(const GBufferKey&) const = default;
    };

    struct GBufferEntry
    {
        GBufferKey key;
        OwningPointer<GBufferShader> shader;
    };

    // What the frame before this one drew with, for the G-buffer's motion:
    // its view-projection without the jitter, and each DrawInstance's world
    // matrix and, when skinned, joint palette.
    struct PreviousFrame
    {
        const GpuModel* model = nullptr;
        bool valid = false;
        Mat4 viewProjection;
        Vector<Mat4> worldMatrices;
        Vector<Vector<Mat4>> palettes;
        float timeSeconds = 0.f;
        Blocks::WindMoment wind;
    };

    // What the wind is to a draw of this material, now and the frame before.
    Blocks::WindValues windFor(const GpuMaterial& material,
                               const RenderOptions& options) const;

    // Draws options, on the way to the ones asked for where they differ.
    void renderShown(GPU::Frame& frame,
                     const GpuModel& model,
                     const SceneCamera& camera,
                     const RenderOptions& options,
                     const RenderOptions& asked,
                     const ModelDeformation& deformation);

    // Traces as asked, for no draw to read, until a frame does so with every
    // pipeline ready: what turning ray tracing on waits for.
    void prepareTracing(GPU::Frame& frame,
                        const GpuModel& model,
                        const SceneCamera& camera,
                        const RenderOptions& asked,
                        const ModelDeformation& deformation,
                        int width,
                        int height,
                        bool hasGBuffer);

    // Makes the asked-for counterparts of the scene's pipelines, a few
    // milliseconds' worth a call. True once each has one.
    bool preparePipelinesFor(const GpuModel& model, const RenderOptions& asked);

    // Whether a draw needs a pipeline that pipelineTime has no more room for.
    bool leavesForLater(const PipelineKey& key);

    // Whether the probe asked for is still to be captured, or being captured.
    bool awaitsProbe(const GpuModel& model, const RenderOptions& asked) const;

    bool hasPipeline(const PipelineKey& key) const;
    PbrShader& shaderFor(const PipelineKey& key);
    GBufferShader& gBufferShaderFor(const GBufferKey& key);
    TonemapShader& tonemapShaderFor(const TonemapKey& key);
    const GPU::Texture& hdrTargetFor(const HdrTargetKey& key);

    // The resolved target turned back into radiance, for a luma-weighted
    // resolve; the target itself when there is nothing to expand.
    const GPU::Texture& expandedScene(GPU::Frame& frame, const GPU::Texture& target);
    PbrEnvironment pbrEnvironment(const RenderOptions& options) const;
    GPU::BufferRange streamPalette(Span<const Mat4> palette);
    Vector<ShadowCaster> shadowCasters(const GpuModel& model,
                                       const ModelDeformation& deformation);

    void drawSky(GPU::RenderPass& pass,
                 const Mat4& view,
                 const Vec3& eye,
                 const Blocks::FogSettings& fog,
                 const Mat4& projection,
                 GPU::PixelFormat colorFormat,
                 int sampleCount,
                 const RenderOptions& options);

    void drawGBuffer(GPU::Frame& frame,
                     const GpuModel& model,
                     const SceneCamera& camera,
                     const RenderOptions& options,
                     const ModelDeformation& deformation,
                     int width,
                     int height,
                     bool sampleableDepth);

    void rememberFrame(const GpuModel& model,
                       const SceneCamera& camera,
                       const ModelDeformation& deformation,
                       float aspect,
                       float timeSeconds);

    WaterFrame waterFrameFor(const SceneCamera& camera,
                             const RenderOptions& options,
                             int width,
                             int height) const;

    std::optional<WaterSun> waterSunOf(const GpuModel& model);

    // The light the water throws this frame, in a compute pass of its own;
    // none while options.waterSurface is off or has no caustics.
    void renderCaustics(GPU::Frame& frame,
                        const GpuModel& model,
                        const RenderOptions& options);

    // The water over a copy of what target holds so far, in a pass of its own.
    void drawWater(GPU::Frame& frame,
                   const GPU::Texture& target,
                   const GpuModel& model,
                   const SceneCamera& camera,
                   const RenderOptions& options);

    // The scene with options.effects and particleSystem over it, in a target
    // of their own as the scene's may be the temporal history.
    const GPU::Texture& effectsOver(GPU::Frame& frame,
                                    const GPU::Texture& scene,
                                    const GpuModel& model,
                                    const SceneCamera& camera,
                                    const RenderOptions& options,
                                    float aspect);

    // Puts the shelter's heights after the shading tables for this frame's
    // draws; free while the shelter stays the same.
    void prepareShelter(const RenderOptions& options);

    // The shading tables with the shelter after them, or the model's own.
    const GPU::Buffer& shadingTablesFor(const GpuModel& model) const;

    ResolveExpandShader& preparedExpandShader();

    Mat4 jitteredProjection(const SceneCamera& camera, float aspect) const;

    // Traces this frame's lighting after the G-buffer, for the scene's draws
    // to read (bindTracedLighting).
    void traceLighting(GPU::Frame& frame,
                       const GpuModel& model,
                       const SceneCamera& camera,
                       const RenderOptions& options,
                       const ModelDeformation& deformation,
                       float aspect);

    // Works out this frame's screen-space occlusion after the G-buffer, for
    // the scene's draws to read as they read traced lighting.
    void occludeFromScreen(GPU::Frame& frame,
                           const SceneCamera& camera,
                           const RenderOptions& options,
                           float aspect);

    // Glass drawn over the traced layer reads the overlay's records instead.
    void bindTracedLighting(PbrShader& shader,
                            int targetWidth,
                            int targetHeight,
                            bool overTracedLayer);

    bool readsTracedLighting(bool overTracedLayer) const;

    const GPU::Texture& lightShaftsOver(GPU::Frame& frame,
                                        const GPU::Texture& scene,
                                        const GpuModel& model,
                                        const SceneCamera& camera,
                                        const RenderOptions& options,
                                        float aspect);

    Blocks::ParticleLighting particleLighting(const GpuModel& model,
                                              const RenderOptions& options);

    // Once this frame's shadow maps are drawn, which it leaves as they were.
    void captureReflectionProbe(GPU::Frame& frame,
                                const GpuModel& model,
                                const SceneCamera& camera,
                                float aspect,
                                Span<const ShadowCaster> casters,
                                const RenderOptions& options,
                                const ModelDeformation& deformation,
                                ProbeCapture how);

    // Returns how many transmission layers the transmissive draws make.
    int drawScenePart(GPU::RenderPass& pass,
                      const GpuModel& model,
                      const SceneCamera& camera,
                      GPU::PixelFormat colorFormat,
                      int sampleCount,
                      const RenderOptions& options,
                      const ModelDeformation& deformation,
                      ScenePart part,
                      const SceneColourPyramid* scene,
                      int transmissionLayer);

    // Draws the frame's skin apart and spreads its light; false, with the skin
    // left to the scene pass, where there is none or the frame asks for none.
    bool drawSkinLayers(GPU::Frame& frame,
                        const GpuModel& model,
                        const SceneCamera& camera,
                        const RenderOptions& options,
                        const ModelDeformation& deformation,
                        const GPU::Texture& target);

    Vector<PipelineEntry> pipelines;
    std::optional<GPU::Texture> hdrTexture;
    HdrTargetKey hdrKey;

    // The weight render()'s scene is stored with (compressForResolve), 0
    // outside render() and without a luma-weighted resolve.
    float resolveWeight = 0.f;

    // The frame hashed hair is cut out for, where a temporal resolve that
    // averages its pattern follows.
    std::optional<int> hairAlphaFrame;

    // Whether the last render() asked for a temporal resolve or upscaling that
    // could not run, which leaves each frame's own pattern in the picture.
    bool temporalResolveFailed = false;
    std::optional<GPU::Texture> expandedTexture;
    OwningPointer<ResolveExpandShader> expandShader;
    struct TonemapEntry
    {
        TonemapKey key;
        OwningPointer<TonemapShader> shader;
    };

    // One without bloom and one with, so turning bloom on and off is free.
    std::array<TonemapEntry, 2> tonemapShaders;
    std::optional<EnvironmentLighting> environmentLighting;
    SkyRenderer sky;
    AtmosphereLightingSettings atmosphereSettings;
    std::optional<AtmosphereLighting> atmosphereLight;
    AtmosphereBackground atmosphereBackground;
    std::optional<ReflectionProbe> probe;

    // Runs while a capture in steps draws, and whether it left draws out.
    std::optional<eacp::Time::Stopwatch> pipelineTime;
    bool leftDrawsForLater = false;
    OwningPointer<GPU::StreamingBuffers> jointPalettes;
    // The palettes this frame's shadow casters point at.
    Vector<OwningPointer<Vector<Mat4>>> casterPalettes;
    // What the camera sees, for the G-buffer's draws and the scene's.
    InstanceCuller culler;
    ShadowRenderer shadowMaps;
    SceneColourPyramid sceneColourPyramid;
    Blocks::Bloom bloomChain;
    SceneDraws sceneDraws;

    // The offset render() moves the projection by for temporal
    // antialiasing, in clip space; zero outside render() and with it off.
    Vec2 projectionJitter;
    Vector<GBufferEntry> gBufferPipelines;
    Blocks::GBufferTargets gBufferTargets;
    Blocks::DepthPriming depthPriming;
    // Within a frame, the motion of its solid surfaces alone, which the scene
    // pass's depth starts from; null where it should start empty.
    const GPU::Texture* solidMotion = nullptr;
    SkinLayers skinLayers;
    // Whether this frame's scene pass takes its skin from skinLayers.
    bool skinDrawnApart = false;
    Blocks::TemporalAntialiasing temporal;
    Blocks::TemporalUpscaling upscaler;
    // Under the upscaler, which keeps no depth: a resolve of the small scene, for
    // the depth that depth of field reads where there is hashed hair.
    Blocks::TemporalAntialiasing focusDepth;
    Blocks::AutoExposure exposureChain;
    PreviousFrame previousFrame;

    Blocks::TracedLighting traced;
    const GpuModel* tracedModel = nullptr;
    // Its GpuModel::uploadId: another model may take the same place.
    std::uint64_t tracedUpload = 0;
    OwningPointer<PosedTraceInstances> tracedInstances;
    Blocks::ScreenOcclusion occlusion;
    // Whether this frame's draws read occlusion in traced's place.
    bool occludedThisFrame = false;
    // Whether this frame's draws read traced;the light channels it holds.
    bool tracedThisFrame = false;
    Vec4 tracedFrameView;
    Vec4 tracedFrameLights;
    std::optional<GPU::Buffer> neutralTraced;
    TracingSwitch tracingSwitch {GPU::AsyncPipelines::isSupported()};
    // Whether prepareTracing left the scene's structures to a build that some
    // pipeline was not ready for.
    bool tracedSceneIncomplete = false;
    // Whether this frame's G-buffer kept a snapshot from before its glass,
    // which the opaque lighting is traced from, and whether the glass then
    // traced reflections of its own (TracedLighting::renderOverlay).
    bool tracesBehindGlass = false;
    bool overlayTracedThisFrame = false;
    Blocks::LightShafts shafts;
    Blocks::DepthOfField focus;
    Blocks::MotionBlur shutterBlur;
    // Whether this frame's G-buffer kept a motion snapshot from before its
    // thin glass, which depth of field reads so it focuses past the glass.
    bool focusSeesPastGlass = false;
    Blocks::Particles particles;
    // The same for the particles, whatever made the snapshot, but not past a
    // water surface, which hides them.
    bool particlesSeePastGlass = false;

    WaterRenderer waterRenderer;
    // Its buffer leads with the shading tables, which PbrShader then reads
    // from it.
    Blocks::WaterCaustics waterCaustics {shadingTableRecords()};
    // Whether this frame's G-buffer holds the water, over a snapshot of what
    // lies behind it.
    bool waterDrawnThisFrame = false;

    std::optional<GPU::Texture> particleTexture;
    // The shelter both buffers of shading tables hold now, 0 for none.
    std::uint64_t shelterRevision = 0;
    std::optional<GPU::Buffer> shelteredTables;
};
} // namespace EACPModels::Render
