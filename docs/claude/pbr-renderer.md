# The PBR renderer (`eacp-models-render`)

Sources are in `Lib/EACPModelsRender`, namespace `EACPModels::Render`. It links
`eacp-models-blocks` and builds on it; the blocks themselves are described in
`docs/claude/blocks.md`.

## Linking and building

- It is built only when `EACP_MODELS_BUILD_RENDER` is on (the default), so
  anything that links it (the four PBR demos, `EACPModelsRenderTests`, the web
  golden page) is gated on `if (TARGET eacp-models-render)`.
- The blocks are added first, and are built whether or not
  `EACP_MODELS_BUILD_RENDER` is on.
- Its shader tool links the blocks too.

## Instances and tone mapping

- Its instance buffers hold `Blocks::InstanceTransform` at
  `Blocks::instanceTransformSlot`. `PbrShader` and `ShadowCasterShader` derive
  from `Blocks::ComposedProgram` and pull it behind their `hasInstances`
  override.
- `TonemapShader` maps through `Blocks::applyToneCurve`, one `blocksToneCurve`
  variant per `Tonemapper` (`precompiledTonemapVariants`, listed for D3D12 in
  `Shaders/ShaderSet.cpp`).
- `TonemapShader` reads the blocks' `AutoExposure` and colour grading through
  uniforms, which add no variants.

## `PbrShader` is full

It uses 7 storage buffers and all 16 texture slots. New data goes after the
tables in its `shadingTables` buffer, as the shelter's heights and the
caustics do.

A texture sampled through a `SamplerBinding` must not also be read with
`dimensions()`, `load()` or its own sampling: MoltenVK, which the Android emulator
runs on, then makes no pipeline at all and every draw goes missing. Pass its size
in a uniform, as the base colour's is. `Render/noTextureIsBoth...` checks it, and
`Renderer` logs each program the device made no pipeline for.

## Skin, eye and hair settings

- `Material::surface` reaches `PbrShader` as `surfaceParameters` and the
  `surfaceModel` Int override (`PbrFeatures::surfaceModel`): `isSkin`, `isEye`
  and `isHair` in `define()`, listed in `skinVariants()`, `eyeVariants()`,
  `hairVariants()` and, for what else the Human demo draws, `humanVariants()`.
  Unlit draws ignore the surface model.
- Hair (`Shaders/HairShading.h`) goes by the mesh's tangent, root to tip, and
  ignores the anisotropy, diffuse-transmission and multiscatter settings.
  `RenderOptions::reducedHair` leaves TRT out. Its shadow is read at several
  depths towards the light, so that it fades with the hair crossed; a ray-traced
  shadow has no such depth and stays hard.
- Hair's lobes need no normal, so `HairShading::Strand` weighs them by the normal
  map's: without `reflectionShare` and `throughShare`, hair facing away from a rim
  light turned into a wide white streak. `strandDifference` varies tilt and
  roughness across the card, by bands along u of the base colour texture.
- Dark hair looks auburn under `Tonemapper::KhronosPbrNeutral`, the default: it
  takes up to 0.04 off every channel, which is most of a dark brown's blue.
  Judge hair's colour under `AcesHill`, or `Clamp` in tests.
- Hashed hair is uploaded as `AlphaMode::Mask`. `HairShading::isCutAway` cuts it
  out alike in `PbrShader` and `GBufferShader`: by `hairResolvedAlphaThreshold`
  under a temporal resolve or upscaler (`Renderer::hairAlphaFrame`), and by the
  cutoff without one. Plain hashed noise loses sparse hair to the resolve's
  history clip. Shadow casters always use the cutoff.
- eacp's compute upscaler (Android, and any device without a platform upscaler)
  keeps too short a history to average hashed hair: it shows dots even standing
  still. At `DeviceQuality::Reduced` hair is therefore cut by the cutoff under it
  (`RenderOptions::plainHairUnderFallbackUpscaler`), with `alphaKeptAtDistance`
  giving back what the mips lose. A 1080 x 2400 phone draws at a scale of 0.6, so
  it upscales; a web canvas of up to 1280 x 720 pixels does not. At Full, the
  compute upscaler still shows the dots (Windows and Linux above 2560 x 1440).
- Hashed hair's pattern shows wherever one frame's own G-buffer is read after the
  resolve. Depth of field therefore reads the depth resolved alongside the colour
  (`TemporalSettings::keptDepth`, `Blocks::FocusDepth`), from
  `Renderer::focusDepth` under the upscaler; past thin glass it still reads the
  frame's own. `GBufferShader` marks the hair `ditheredCoverage`, and the resolve
  gives a new frame near it 0.03 of the result, not 0.1. The platform's upscaler
  cannot be told so: hair over skin keeps faint dashes at a render scale of 0.5.
- An eye (`Shaders/EyeShading.h`) has its iris centred at uv (0.5, 0.5), with a
  vertex there, and its clearcoat is the cornea. `GpuVertex::curvature` holds
  `eyeTilts` for it: how far each normal leans from the way the eye looks, from
  which the shader finds that direction at every pixel. Without it the view
  would bend by the cornea's own slope and the iris would swim.
- Skin has F0 0.028 whatever its ior, two highlights from direct lights and one
  environment read at the roughness between them. `skinCavity` comes from the
  detail normal's slopes, which are drawn for skin alone.
- Skin's light from behind needs `KHR_materials_diffuse_transmission`, and a
  `KHR_materials_volume` thickness in metres to redden and weaken it.
- All of skin's diffuse light meets in `skinDiffuseLight`: soften it there, and
  send new diffuse terms through `setSkinDiffuseApart`.
- `RenderOptions::skinDiffusion` spreads that light in screen space instead:
  unset, it is on for `DeviceQuality::Full` and off for Reduced and the web. It
  needs a single-sampled scene and opaque or masked skin; with MSAA, in
  reflection probes, in `drawScene` into a caller's pass and for blended skin the
  light still wraps.
- It draws skin into `SkinLayers` (`Skin/`) before the scene pass, with
  `PbrOutput::SkinLayers`, a `PbrShader` of its own whose variants are
  `precompiledSkinLayerVariants()`. That one has no wrap, no blurred normals and no
  shadow offset, so that nothing is softened twice. The layers over the skin and
  the haze are multiplied into its colour target, and so is part of the occlusion
  (`cavity`): without it nostrils and the line between the lips fill with light,
  and with all of it the corners of the eyes glow.
- `SkinLayers::composite` comes first in the scene pass and writes the skin's own
  depth, read from its depth buffer: the G-buffer's view depth is a half float and
  would let an eye through its lids.
- The skin pass tests against skin alone, so light also spreads from skin under
  hair and collars. Skin that clothes hide for good should be cut from the mesh.
- Direct lights wrap around skin through `ShadingTables::skinWrap`
  (`Shaders/SkinShading.h`), a channel at a time. The curvature it needs is a
  vertex's (`GpuVertex::curvature`, filled on upload for skin materials only):
  from screen derivatives it showed every triangle of a real head.
- Skin reads its shadow maps a few scatter lengths off the surface, so that its
  own far side does not cut the wrapped light off. A scene that is not in
  metres sets `RenderOptions::worldUnitsPerMetre`.
- `Material::detail` is `MaterialMap::detailNormal`: its tiling is multiplied
  into its uv rows and its strength is in `surfaceParameters[1].w()`.
- All 16 `MaterialMap` places are taken: another map needs a ninth uv matrix.

## Shadows

- `ShadowRenderer` keeps its maps in the blocks' `CascadedShadowMap` (fitted
  to the scene by `fitDirectionalCascades`, handed over with `setCascades`),
  `SpotShadowMaps` and `PointShadowMap`.
- It prepares `ShadowCasterShader` (the deforming, alpha-tested caster, the
  renderer's own) with `Blocks::makeShadowCasterPipeline`.
- `PbrShader` reads the `ShadowRenderer`'s `ShadowRecords` buffer through the
  blocks' lookups with `pbrShadowFilter` (`Taps9`) fixed, so it adds no
  variants.
- Keep shadow maths and lookups in the blocks, not here.

## G-buffer and temporal antialiasing

- With temporal antialiasing (or `RenderOptions::gBuffer`) it draws
  `GBufferShader` into the blocks' `GBufferTargets` first, with motion from
  the previous frame's transforms it keeps, then resolves through the blocks'
  `TemporalAntialiasing`.
- Keep the jitter, resolve, exposure and grading maths in the blocks.

## Ray-traced lighting

- `RenderOptions::rtReflections`, `rtShadows` and `rtAo` are all off by
  default.
- They run the blocks' `TracedLighting`, after the G-buffer, over the trace
  geometry each `GpuModel` builds at upload (`Tracing/`, rest pose, placements
  refitted per frame).
- `PbrShader` reads its records in the `hasTracedLighting` variant (listed for
  D3D12 in `PrecompiledVariants.h`).
- The blocks' `Tracer` runs on eacp's ray queries (hardware or eacp's compute
  fallback; prepared with no pass open before the pass that traces), and its
  kernels are precompiled with the blocks' other programs.

## Screen-space occlusion

- `RenderOptions::screenOcclusion` (off by default) runs the blocks'
  `ScreenOcclusion` after the G-buffer. `PbrShader` reads its records through
  the `traced` binding in the `hasScreenOcclusion` variant, which is far
  cheaper than `hasTracedLighting`, and scales the same `occlusion`.
- It sees skinned meshes as posed. A frame with ray-traced lighting skips it.

## Light shafts and depth of field

- `RenderOptions::lightShafts` and `depthOfField` draw the blocks'
  `LightShafts` (before the temporal resolve) and `DepthOfField` (after it).
- Keep the tracing, denoising, march and lens maths in the blocks.
