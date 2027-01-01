# The blocks library (`eacp-models-blocks`)

Sources are in `Lib/EACPModelsBlocks`, namespace `EACPModels::Blocks`.
`Apps/BlocksScene` assembles the blocks as a game would.

## Linking and building

- It links only `eacp-models` and `eacp-gpu`, never `eacp-models-render`, and
  is built only `if (EACP_HAS_GPU)`.
- Its shaders are precompiled (`eacp_add_precompiled_shaders`), so new
  shader-authoring sources join that call's `SOURCES` too. Receiver sources
  join the shader tool's `SOURCES`.

## Programs, variants and instances

- Every block draws into a pass the caller opened.
- A program's only variants are the `blocksShadowFilter` and `blocksToneCurve`
  overrides. On D3D12 a game lists the pairings it draws with through
  `makeBlockVariants` in its `EACP_SHADER_SET`.
- Uniform groups visit under `blocks`-prefixed names so they merge into one
  uniform block.
- Instances come in two streams: `InstanceTransform` at slot 1 and the game's
  own struct at slot 2.
- `ShaderProgram::prepare` builds a pipeline each time. A block told its
  pass's formats every frame keeps its programs in `PipelinePrograms`; never
  call `prepare` per frame.

## Shadows

- `CascadedShadowMap` keeps its cascades as layers of one depth 2D array (the
  layout every backend samples with a comparison). It splits them with
  `EACPModels`'s `cascadeSplits` and `cascadeSliceSphere`.
- Its receiver reads the same `blocksShadowFilter` override, so it adds no
  variants; a game lists a cascaded program with the same `makeBlockVariants`.
- Every map (`ShadowMap`, `CascadedShadowMap`, `SpotShadowMaps`,
  `PointShadowMap`) is made of `ShadowTargets.h`'s target, caster pipeline and
  caster pass.
- The receivers' lookups (`sampleCascadedShadow`, `sampleSpotShadow`,
  `samplePointShadow`) take what they read as expressions and their filter as
  a `ShadowFilterChoice` (the override, or one fixed), so the uniform
  receivers and the PBR renderer share them.
- `sampleSoftSpotShadow` has only comparisons to find blockers with: eacp
  refuses a plain read of a comparing map, and a second binding would cost a
  texture slot. Each tap bisects for its blocker by ratio, never evenly, which
  would smear contacts by a share of the lamp's distance. Its comparisons
  follow the receiver's plane, or a lit floor would shade itself.
- Its filter radius is half the penumbra. `SoftSpotShadowTests.cpp` measures the
  widths, and writes them and a picture to the golden output's `Blocks` folder.

## Skin, eyes and hair

- `Shading/Skin.h`, `Eye.h` and `Hair.h` are functions only, each on the CPU
  and for a shader from one template. The PBR
  renderer's `EyeShading.h` and `HairShading.h` build on the last two.
- `Skin.h` has the diffusion profile and its blur kernel, the light through
  thin parts, the two-lobed shine, and the shine's occlusion and cavities.
- `SkinDiffusion` blurs the diffuse light alone, in screen space, with no pass
  open: depth goes in the light's alpha and the scatter radius in the
  albedo's, 0 where it is not skin.
- `Eye.h` works in texture coordinates from the iris's centre, with the view
  and light in the eye's tangent frame.
- `Hair.h`'s lobes hold the strand's cosine: multiply them by the light and its
  shadow, not by n.l. `HairLobeSet::WithoutTrt` is for phones and the web.
- `hairAlphaThreshold` takes `hairPixelSize` (derivatives, so fragment shaders
  only) and a frame index, which stays 0 without a temporal resolve.

## Tracing

- `Tracer` runs on eacp's ray queries (hardware or eacp's compute fallback).
  It is prepared with no pass open, before the pass that traces.
- Its kernels are precompiled with the blocks' other programs.

`docs/claude/pbr-renderer.md` says how the PBR renderer uses `TracedLighting`
and the other blocks.

## Tests

- `EACPModelsBlocksTests` is `Tests/BlocksTests.cpp` (CPU) and
  `Tests/BlocksRenderTests.cpp` (GPU, skipped without a device). It writes
  PNGs to `<build>/Tests/GoldenOutput/Blocks/`.
- Where the build has `eacp-models-blocks-shaders`
  (`EACP_MODELS_BLOCKS_PRECOMPILED`) it also checks the blocks' programs load
  precompiled.
- Tests cover the libraries only; the apps are demos and are not tested.
