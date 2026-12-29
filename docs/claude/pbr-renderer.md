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
