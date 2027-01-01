# EACPModels

3D models (glTF 2.0, for example made in [Blender](https://www.blender.org)),
loaded and rendered with [eacp](https://github.com/eyalamirmusic/eacp).

Four static libraries and eleven demo apps:

- `eacp-models` (`<EACPModels/EACPModels.h>`) loads glTF 2.0
  (`.gltf`, `.glb`), OBJ and, through a headless Blender, `.blend` scenes into
  CPU memory without a GPU. It reads meshes, PBR materials and their
  extensions, textures, nodes, cameras, punctual lights, skins, morph targets
  and animation clips, and plays the clips back.
- `eacp-models-render` (`<EACPModelsRender/EACPModelsRender.h>`)
  draws a loaded model with eacp's GPU layer on Metal, Vulkan, D3D12 and
  WebGPU: metallic-roughness PBR with image-based lighting from an `.hdr`,
  punctual lights with shadow maps, GPU skinning and morphs, instancing,
  alpha mask and blend, and a tonemapping pass. It is built on
  `eacp-models-blocks`: its instances are the blocks' `InstanceTransform`,
  its tonemappers the blocks' tone curves, and its shadow maps and lookups
  the blocks' cascaded, spot and point shadows.
- `eacp-models-blocks` (`<EACPModelsBlocks/EACPModelsBlocks.h>`)
  is the pieces a game assembles its own renderer from, around its own
  shaders: vertex layouts, instancing, culling, shadow maps (directional,
  cascaded, spot and point), stylised shading, a sky and a quality governor. See
  [Building blocks for a game's own shaders](#building-blocks-for-a-games-own-shaders).
- `eacp-models-ui` (`<EACPModelsUI/EACPModelsUI.h>`) is on-screen controls
  over a view that draws with the renderer or the blocks: the settings button and
  panel of [Render resolution](#render-resolution), and the command line
  options that draw a demo off-screen (`Capture.h`).

```cpp
#include <EACPModels/EACPModels.h>

auto result = EACPModels::importGltf("Scene.glb");
```

On success, `result.model` contains the scene and any warnings. On failure,
`result.error` describes the problem. The overload taking a byte span accepts
an optional directory for external resources. Relative URIs must resolve
within that directory (the working directory by default) or within the file's
parent directory for path-based imports. Embedded data URIs also work.
`importModel` picks the importer from the file's extension. `appendModel`
(`Scene/ModelMerging.h`) adds one loaded model to another, so the two draw as
one, and returns where the added one's nodes, materials and other lists start.

## Meshes for a game's own renderer

A game that draws with its own shaders and vertex layout takes the triangles
out with `extractMeshes` (`Extraction/MeshExtraction.h`), with no GPU: one
`ExtractedMesh` per material by default, each a set of flat arrays (only the
attributes asked for) and `uint32_t` indices, with its bounds, its bounding
radius around the origin, its material's name and its colour.

```cpp
auto options = EACPModels::MeshExtractionOptions {};
options.attributes.uv0 = true;
options.colours = EACPModels::VertexColours::FromMesh;
options.palette.setSrgbColour("Hay", {0.93f, 0.78f, 0.35f, 1.f});

auto meshes = EACPModels::extractMeshes(model, options);
const auto* hay = EACPModels::findExtractedMesh(meshes, "Hay");
```

- `transforms`: `BakeIntoVertices` (the default) applies each node's world
  matrix and `EXT_mesh_gpu_instancing` instances to the vertices, reversing the
  winding under a mirror; `KeepAsPlacements` leaves the vertices in their
  mesh's space and lists every node (and instance) that draws the mesh as a
  `MeshPlacement`, for a game that instances it.
- `grouping`: `OnePerMaterial` merges the primitives that share a material
  (across the scene when baked, within a mesh when kept), `OnePerPrimitive`
  keeps them apart, `OneForEverything` puts every material in one mesh.
- `colours`: none, the mesh's `COLOR_0`, the material's colour, or both
  multiplied. The material's colour is the `MaterialPalette`'s for its name
  when it has one, else its base colour, so a game can recolour a model by
  material name.

`Extraction/MaterialColours.h` has the sRGB conversions, each material's base
colour in linear and sRGB (`listMaterialColours`), and `findMaterialIndex`.

## Posing a model without the renderer

A game that draws a character its own way poses it on the CPU with
`PoseEvaluator` (`Animation/PoseEvaluation.h`), from a clip at a time, a
crossfade between two clips, an `AnimationPlayer` or any `Pose`:

```cpp
auto evaluator = EACPModels::PoseEvaluator {model};
evaluator.setOverride("Head", turnTowardsTarget); // (local, parentWorld) -> local

const auto& pose = evaluator.evaluate(player);

for (const auto& part: evaluator.getRigidParts()) // mesh nodes without a skin
{
    auto world = pose.worldMatrixOf(part.nodeIndex, placement);
    auto normals = pose.normalMatrixOf(part.nodeIndex, placement);
    // part.boneNodeIndex: the joint the part hangs from, or -1
}
```

The `EvaluatedPose` also holds each skinned mesh node's joint palette
(`skinPaletteOf`), each mesh node's morph weights, every node's matrix
relative to another (`matrixRelativeTo`), and gives the posed bounds
(`posedBounds(model, pose)`). An override replaces a node's local transform
as the hierarchy is composed, parents first, so its children follow it. The
renderer's `PoseDeformation` and `AnimatedModel` are built on the same
`EvaluatedPose`, and `AnimatedModel::showPose` draws one.

For a person who walks, breathes, blinks and looks about, see
[docs/human.md](docs/human.md).

## Building blocks for a game's own shaders

`eacp-models-blocks` (namespace `EACPModels::Blocks`) links only
`eacp-models` and `eacp-gpu`, not `eacp-models-render`, so a game
can use it without the PBR renderer; the renderer links the blocks, not the
other way round. It is built where eacp reports
`EACP_HAS_GPU`, and its own shaders are precompiled
(`eacp_add_precompiled_shaders`). Nothing opens a pass: every block draws
into a pass the caller opened.

| Module | What it has |
| --- | --- |
| `Program/` | `ComposedProgram`, a `ShaderProgram` whose authoring calls are public so shading functions outside `define()` can use them; `makeBlockVariants`; `PipelinePrograms`, a prepared program kept for each pipeline a block is asked to draw in |
| `Mesh/` | Vertex layouts from 20 to 32 bytes (`PositionNormalVertex`, `PackedPositionNormalVertex`, `PositionNormalColourVertex`, `PositionNormalUvVertex`), or a game's own; `GpuMesh` and `uploadMesh` from an `ExtractedMesh` |
| `Culling/` | `Frustum`, `BoundingSphere` |
| `Instances/` | `InstanceLists` (each mesh's instances this frame), `InstanceStreams` (one pass's instances on the GPU), `drawInstances` |
| `Shadows/` | `ShadowMap`, `fitOrthographicShadow`, `ShadowCasters`, and `ShadowReceiverUniforms` with `sampleShadow` for a game's fragment shader; `CascadedShadowMap`, `fitShadowCascades` and `CascadedShadowReceiverUniforms` for a view that reaches further than one map covers; `SpotShadowMaps` and `PointShadowMap` for local lights, read with `sampleSpotShadow` and `samplePointShadow`; `ShadowTargets.h`, the target, caster pipeline and caster pass every map is made of |
| `Shading/` | `Shading::` functions (lambert, wrapped diffuse, specular, rim, hemisphere ambient, haze, value noise, `shadeStylised`), `ToneCurve`, the uniform groups in `SceneUniforms.h`, and `Wetness` with `WetnessUniforms`: rain-darkened stone, and puddles the drops ring |
| `Sky/` | `GradientSkyProgram`: a gradient and a sun glow behind everything; `Atmosphere`: a physical sky with sun, moon, stars and storm clouds, whose CPU tables give the lights at the ground and the sky's spherical harmonics, and which `AtmosphereTextures` and `AtmosphereSkyProgram` draw behind a scene or into a cube |
| `Bloom/` | `Bloom`, a physically based bloom (13-tap downsample with a Karis average on the first level, tent upsample) in half-size RGBA16Float levels it owns; `BloomCompositeUniforms` with `composeBloom` for a game's present program, or `BloomCompositeProgram`; `BloomSettings` |
| `GBuffer/` | `GBufferTargets`, a thin G-buffer of two RGBA16Float targets (world normal and roughness; motion in uv, view depth and coverage) and their depth, and `makeGBufferTexels` with `motionInUv` for a game's prepass program; `DepthPriming`, which starts the scene pass from the prepass's depth |
| `Temporal/` | `TemporalAntialiasing`, a resolve that blends the scene with its reprojected history (`TemporalResolveProgram`); `getTemporalJitter`, `getJitteredProjection`, `getMotionInUv`; `TemporalSettings` |
| `Effects/` | `SceneEffect`s, drawn over a finished scene in HDR and hidden by its depth: `Waterfall` (a torn, refracting sheet and its foam), `Flames` (with `flameFlicker` for their light) and `LightningBolt`; the first two may show in still water (`EffectMirror`). `CircuitWorld` redraws the scene as glowing circuit traces and contours, revealed by a sphere growing from a point, with `CircuitTint` capsules that give the contours of whoever is in them a colour of their own. The PBR renderer draws `RenderOptions::effects` |
| `Exposure/` | `AutoExposure`, the scene's mean log luminance measured and adapted on the GPU into a 1 x 1 texture; `ExposureUniforms` with `exposureOf` for a game's present program; `AutoExposureSettings`, `adaptLuminance` |
| `Grading/` | `ColourGradingUniforms` with `applyColourGrading` (contrast, saturation, lift, gamma, gain) for a game's present program; `ColourGradingSettings`, `gradeColour` |
| `Lens/` | `LensUniforms` with `loadThroughLens` (chromatic aberration and barrel distortion), `applyVignette` and `applyGrain` for a game's present program, packed by `packLens`; the star streaks `Bloom::render` draws; `LensSettings` |
| `Particles/` | Two systems. `Particles`, fireflies, pollen and dust motes placed in the vertex shader from the time alone: soft round sprites, `Emissive` or `Lit` by the scene's lights through the sun's cascades; `ParticleField`. `ParticleSystem`, simulated in compute and drawn as soft, lit quads, born in areas or one by one as the game says (`suppliedBirths` and `ParticleEmitter::bear`, for what moving things throw off), bouncing where they land (`bounce`), shaded by the sun's cascades where the settings ask (`shadowing`), its puffs torn (`raggedness`) and drawn out (`stretchSeconds`) for smoke; `ParticlePresets.h` has rain, splashes, mist, fireflies, leaves and a waterfall's spray; `RainHits`, the same drops' landings on the CPU. The PBR renderer has them as `RenderOptions::particles` and `RenderOptions::particleSystem` |
| `Present/` | `ScaledTarget`, the scene drawn at fewer pixels and presented to the frame through `UpscaleProgram` (a sharp Catmull-Rom filter without ringing), for a renderer without the depth and motion `TemporalUpscaling` needs |
| `Quality/` | `QualityGovernor`, a level picked from the GPU's frame times, or from the interval between frames with the CPU's and any GPU times; `ResolutionSetting`, the render scale a person picks or Auto within a pixel budget |
| `Trace/` | Ray tracing: `Tracer` (`makeTracer`) on eacp's ray queries, hardware where the device has them and eacp's compute fallback elsewhere, camera and G-buffer rays, shading at hits, `TraceDenoiser` (temporal accumulation and a-trous passes); `TracedLighting`, ray-traced reflections, shadows, ambient occlusion and one-bounce global illumination from a G-buffer; `RayTracingTier` (`chooseRayTracingTier`: `Full`, or `Reduced` on the web) |
| `Occlusion/` | `ScreenOcclusion`, ambient occlusion from a G-buffer at half its size, with a second, tighter darkening where surfaces touch; it needs no ray tracing and sees animated characters as posed; a game's shader reads it with `sampleScreenOcclusion`; `ScreenOcclusionSettings`. The PBR renderer has it as `RenderOptions::screenOcclusion` |
| `Marks/` | `SurfaceMarks`, ribbons laid on a surface by what moves over it (skid marks, tracks), built once as a `SurfaceMarkMesh` whose points know when they were laid, shown as they stand at a moment, fading with age and looping if asked; they darken what is lit under them. The PBR renderer has them as `RenderOptions::surfaceMarks` |
| `Volumetrics/` | `LightShafts`, the light a thin haze scatters toward the camera, marched against the shadow maps for a sun and up to `maxLightShaftSpots` spots; `LightShaftSettings` |
| `Focus/` | `DepthOfField`, a thin lens's circle of confusion (`circleOfConfusion`) from the G-buffer's view depth, near and far in one gather; `DepthOfFieldSettings` |
| `Water/` | Two systems. `WaterSettings` with `WaterUniforms`, a pool's procedural waves, rings and caustics worked out in the shader from the time alone, which the PBR renderer draws with `RenderOptions::water`. `RippleSimulation`, a wave equation in compute that drops and strokes disturb, read with `RippleReceiver`; `WaterCaustics`, the light the rippled surface throws, read with `CausticReceiver`; `WindWaves`, and the optics of a surface and its depths (`dielectricFresnel`, `WaterMedium`), which the PBR renderer draws with `RenderOptions::waterSurface` |
| `Shelter/` | `ShelterMap`, the height of what stands over the ground, so that rain, splashes and `Wetness` leave dry what is under a roof |
| `Wind/` | `Wind`, a lean, gusts and flutter for vertices with a sway and a phase, one function for shaders and the CPU. In the PBR renderer `letSway` names the materials `RenderOptions::wind` moves |

- **Variants.** A program's only variants are two pipeline overrides,
  `blocksShadowFilter` (0, 1, 4, 9 or 16 taps) and `blocksToneCurve` (0 to
  3). On Metal, Vulkan and WebGPU they specialise one blob. On D3D12 list
  each pairing the game draws with in its `EACP_SHADER_SET`:
  `visitWithOverrides<MyProgram>(makeBlockVariants(filters, curves, base))`.
- **Uniforms.** The groups (`CameraUniforms`, `StylisedLightUniforms`,
  `HazeUniforms`, `SkyGradientUniforms`, `ShadowReceiverUniforms`) are
  program members visited from `reflectMembers` under `blocks`-prefixed
  names, so they and the game's own uniforms merge into one uniform block.
- **Instances.** Two vertex streams: slot 1 holds `InstanceTransform`, which
  the shadow casters share, and slot 2 the game's own per-instance struct.
  Each pass makes one arena write per stream, binds the program once and
  makes one instanced draw per mesh.
- **Cascaded shadows.** `CascadedShadowMap` splits the view from the camera's
  near plane to `shadowDistance` into up to four cascades with
  `EACPModels::cascadeSplits`, fits each slice's bounding sphere
  (`cascadeSliceSphere`, the same however the camera turns) with
  `fitOrthographicShadow`, snapped to whole texels, and keeps one layer per
  cascade in a depth 2D array, which Metal, Vulkan, D3D12 and WebGPU all
  sample with a hardware comparison. A game opens `beginCasterPass(frame,
  cascade)` for each, culls with `getCasterFrustum(cascade)` and draws with
  the same `ShadowCasters`. In the shader, `sampleShadow` on
  `CascadedShadowReceiverUniforms` picks the cascade by the receiver's view
  depth, filters it as a single map is filtered, and over the last
  `blendBand` of each slice fades into the next cascade (past the last, into
  full light). It reads the same `blocksShadowFilter` override, so it adds
  no variants of its own.
- **Spot and point lights.** `SpotShadowMaps` keeps several spot lights'
  perspective maps as layers of one depth 2D array (`fitSpot` from the
  light and its `localShadowRange`), and `PointShadowMap` a point light's
  depth cube, one caster pass per face. Both draw through `ShadowCasters`,
  and give the volume to cull a pass's casters with (`getCasterFrustum`).
- **Lookups over your own data.** `sampleCascadedShadow`,
  `sampleSpotShadow` and `samplePointShadow` take what they read as
  expressions (`CascadedShadowLookup`, `SpotShadowLookup`,
  `PointShadowLookup`), so a program that keeps its lights' shadows in a
  storage buffer, as the PBR renderer does, reads them with the same code.
  Their filter is a `ShadowFilterChoice`: the `blocksShadowFilter` override,
  or a `ShadowFilter` fixed in the program, which adds no variants.
- **The PBR renderer on the blocks.** `eacp-models-render`'s
  `ShadowRenderer` keeps its cascades in a `CascadedShadowMap` (fitted to the
  scene's bounds and handed over with `setCascades`), its spot lights in
  `SpotShadowMaps` and its point light in a `PointShadowMap`, draws its
  skinned, morphed and alpha-tested casters through the blocks' caster
  pipeline, and reads them in `PbrShader` through the blocks' lookups with
  `ShadowFilter::Taps9` fixed. Each map draws only the casters in its own
  volume (`ShadowSettings::cullCasters`) and is kept while its light and they
  are still (`reuseMaps`); `farCascadeInterval` draws the far cascades by
  turns, `cascadeMargin` fits every cascade wider (0.2 for 20% wider texels)
  so that a moving camera keeps them, and `windInterval` moves the shadows of
  what sways only every so many frames. `SceneDraws::shadows` counts what was drawn, culled and reused.
- **The PBR renderer under a live sky.** `Renderer::setAtmosphere(atmosphere)`
  lights the scene from an `Atmosphere` in place of an `EnvironmentLighting`,
  every frame it changes, and draws it as the sky with
  `RenderOptions::showSky`, sharp at every pixel and with its motion in the
  G-buffer. Diffuse light is the newest atmosphere's at once; the reflected
  cube (`AtmosphereLighting`) is baked over seven frames into a second cube
  and exchanged whole, scaled in between to the newest sky's brightness.
  `KeyLight::apply(gpuModel, atmosphere.getKeyLight())` puts the sun or the
  moon on the model as its first directional light, so shadows, traced rays,
  light shafts and fog follow it, and holds its direction for the first
  twentieth of a degree so that a slow sun's shadows do not crawl.
  `setAtmosphereNow` with `resetTemporalHistory` jumps in time.
- **Reflection probe.** `Renderer::setReflectionProbe({.position, .roomBounds})`
  captures the scene around a point into a cube in the next frame, through the
  ordinary scene pass, and prefilters it as an environment's is; later frames
  cost nothing. A reloaded model or a rebuilt GPU device captures it again, and
  so does `recaptureReflectionProbe()` for changed lights. `radianceClamp` dims
  small bright lights that would sparkle. Surfaces then reflect the cube in
  place of the environment's, coats, flakes and glass included, at the radiance
  it was captured with, whatever `environmentIntensity` is; traced reflections
  go over it, and diffuse light stays the environment's. Each lookup is
  projected onto the walls of `roomBounds` (box projection), so reflections
  line up with an axis-aligned box of a room. The projection fades out over a
  tenth of the room's smallest side outside the bounds, and surfaces further
  out read the cube unprojected, as they do everywhere with empty bounds or
  ones `position` is not inside. It costs one shader override
  (`hasLocalLighting`) and no texture slot; without a probe, nothing.
  `RenderOptions::reflectionProbe` off leaves it out of a frame, and
  uncaptured until a frame wants it.
- **Bloom.** `Bloom::render(frame, hdrTarget, settings)`, with no pass open,
  downsamples the resolved HDR scene through `mipCount` half-size levels
  and tent-filters back up, each level adding to the one above, in passes of
  its own; `setComposite` then points a program's `BloomCompositeUniforms` at
  the result, which `composeBloom` adds to the scene before the tone curve
  (`scene + bloom * intensity`, so it never darkens a pixel). `radius`
  scales the upsample tent, and `threshold` with `softKnee` is a soft knee
  on the HDR scene before exposure: by default only what is brighter than
  1 glows (knee 0.5, intensity 0.5) and the dim scene is left as it was; 0
  blooms everything. Disabled settings draw nothing and keep no targets.
  The PBR renderer turns it on with `RenderOptions::bloom.enabled`.
- **Frustum culling.** The PBR renderer draws only the primitives, and the
  `EXT_mesh_gpu_instancing` instances, whose bounds the camera sees
  (`RenderOptions::frustumCulling`, on by default; `lastSceneDraws()` counts
  what it left out). Skinned and morphed primitives are always drawn, and
  shadow maps and ray tracing keep the whole scene.
- **Antialiasing.** MSAA (`RenderOptions::sampleCount`, 4 by default)
  smooths edges but shades once per pixel, so a highlight running along a
  tube a pixel wide still crawls. `sampleShading` shades every covered
  sample instead (`PbrShadingRate::PerSample`), as supersampling would, for
  sampleCount times the fragment work. `lumaWeightedResolve` (on unless
  bloom is) stores the scene as `compressForResolve` before the resolve and
  expands it after, so edges against bright emissives resolve as smoothly as
  dim ones. `specularAntialiasing` (`SpecularAntialiasing`, Tokuyoshi and
  Kaplanyan's widening of the roughness by the normal's screen-space
  variance, `Shading::antialiasedRoughness` in the blocks) is off by
  default: it calms sparkle but broadens and brightens thin glossy metal.
- **Temporal antialiasing.** `TemporalAntialiasing::beginFrame` gives the
  frame's sub-pixel jitter (Halton 2, 3, `jitterSampleCount` positions),
  which `getJitteredProjection` adds to the projection both the G-buffer and
  the scene are drawn through. The G-buffer's motion is measured through
  the projection without the jitter, from last frame's transforms, so a
  still scene has none. `resolve(frame, hdrScene, motion, settings)` reads
  last frame's result where each pixel's nearest neighbour came from
  (Catmull-Rom), clips it to the box the current 3x3 neighbourhood spans in
  YCoCg, and blends `currentWeight` of the new frame in, both weighted by
  1 / (1 + luma). A resize, `resetHistory()` or a history that falls off the
  screen shows the current frame alone. Everything stays within WebGPU's
  default limits: two 8-byte targets in the prepass, three textures in the
  resolve. The PBR renderer turns it on with
  `RenderOptions::temporalAntialiasing.enabled` (and draws the G-buffer
  alone with `RenderOptions::gBuffer`); it resolves before auto-exposure and
  bloom, and works beside MSAA. Its prepass (`GBufferShader`) writes the
  geometric normal, the roughness and motion from last frame's node
  matrices, joint palettes and camera; morph targets move with this frame's
  weights in both, so their own motion is not in it.
- **Auto-exposure and grading.** `AutoExposure::render` measures the HDR
  scene's mean log2 luminance (clamped to `minLuminance`..`maxLuminance`)
  into a 64 x 64 level, averages it down to 1 x 1 in three passes and eases last frame's value
  towards it (`brighteningSpeed`, `darkeningSpeed`, `deltaSeconds`), all on
  the GPU; the present program's exposure is then `key / adapted`, times its
  own. `ColourGradingUniforms` grades the display colour after the tone
  curve. Disabled, both leave the picture exactly as it was. The PBR
  renderer has them as `RenderOptions::autoExposure` (with `exposure` as the
  compensation) and `RenderOptions::colourGrading`.
- **Ray-traced lighting.** `TracedLighting` traces from the G-buffer's
  surfaces, after the G-buffer and before the scene pass, in compute passes
  of its own: `setScene` with the geometry and each instance's
  `TraceMaterial` (refitted, not rebuilt, by `updateInstances`), `setLights`,
  `setEnvironment`, then `render(frame, gBuffer, camera, settings)`.
  Reflections are one bounce deep and replace the environment's where a
  surface is smoother than the tier's `reflectionRoughnessCutoff`; shadows
  cover up to three lights (rect lights first, which have no map), soft
  from each light's size; occlusion darkens the ambient light within
  `occlusionRadius`. Global illumination
  (`TracedLightingSettings::globalIllumination`, off by default) gathers one
  bounce of diffuse light from surfaces within `globalIlluminationReach`,
  each lit by its own emission and by one light drawn at random and
  shadow-tested, so light does not leak through walls, and from the
  environment where a ray finds nothing; the third record holds it as
  irradiance over pi, and phones (`Mobile`) trace none. Each effect is denoised on its own, reprojected through
  the G-buffer's motion, and `result()` holds three records per trace pixel
  for the scene's shader to read. The `RayTracingTier` sets the trace grid's
  size, the rays per pixel, the roughness reached and the denoiser's passes:
  `Full` traces every pixel, `Reduced` (the web's, by
  `chooseRayTracingTier`) a quarter, with one ray of each kind. Either way
  `fitTraceGrid` shrinks the grid where its largest buffer would pass
  `maxTraceBindingBytes` (128 MiB, the smallest storage binding every
  backend allows, WebGPU's default included), so a 1080p `Full` trace runs
  on about two thirds of the pixels. The PBR
  renderer turns them on with `RenderOptions::rtReflections`, `rtShadows`,
  `rtAo` and `rtGlobalIllumination` (`rayTracingTier`, `rtAoRadius`,
  `rtGlobalIlluminationReach`, `rtGlobalIlluminationClamp`), all off by
  default. Where pipelines are built in the background (the web), turning
  ray tracing on or off shows once the ones it needs are ready, and frames
  are drawn as before until then (`Renderer::setWaitsForRayTracing`). A
  reflection probe first needed with ray tracing off is captured during that
  wait, a face or a prefiltered level a frame.
  Global illumination replaces the environment's diffuse light
  wherever it was traced, under the material's own occlusion alone; glass
  drawn over the traced layer, and tiers that trace none, keep the
  environment's. The effects run over the trace geometry each `GpuModel` builds at upload (rest pose: skinning and
  morphs are not followed; instanced nodes are), where glass and blended
  surfaces leave `tracedOccluderMask` out of their instances' masks, so
  they show in reflections but cast no traced shadow. A traced surface has one
  material all over: its factors times the average of its base colour,
  metallic-roughness and emissive textures. Its `PbrShader` reads the
  records in the `hasTracedLighting` variant.
- **Light shafts and depth of field.** `LightShafts::render` marches the
  haze behind each pixel at a reduced size against the shadow maps drawn
  this frame, for the first sun and the first `maxLightShaftSpots` (six)
  spots, and adds it to the
  scene before the temporal resolve, which smooths the march's jitter.
  `DepthOfField::render` blurs the scene by a thin lens's circle of
  confusion (focus distance, focal length, f-number, sensor height, capped
  at `maxRadiusPixels`), after the temporal resolve and before
  auto-exposure and bloom. The PBR renderer has them as
  `RenderOptions::lightShafts` and `RenderOptions::depthOfField`, off by
  default; either turns the G-buffer on.
- **Particles.** A `ParticleField` is one population in a box: its count (up
  to `maxParticlesPerField`), sizes, colour, drift, wander, flicker and
  lifetime. Nothing is simulated or uploaded: `ParticleMotion` works out
  each sprite from its index and the time in the vertex shader, and
  `getParticleAt` gives the same answer on the CPU. `Lit` fields scatter
  the sun, read through its `CascadedShadowMap` so motes glint inside the
  shafts, the `maxParticleLights` (eight) local lights that reach the box
  most brightly, unshadowed, and an ambient term. `Particles::draw` draws
  into the scene's pass; `Particles::drawOver` adds them after the temporal
  resolve and depth of field, soft against a G-buffer's depth. With
  `ParticleView::lens` set to the depth of field's settings each one out of
  focus is an even disc as wide as its own circle of confusion, holding the
  light it had. The PBR renderer has them as `RenderOptions::particles`,
  moved by `RenderOptions::timeSeconds`.
- **Lens.** `RenderOptions::lens`, off by default, is a camera's finish, read
  by the tonemap through uniforms: barrel distortion and chromatic aberration
  as it samples the HDR scene, a cos^4 vignette before the exposure, and film
  grain on the display colour, which keeps its mean. `lens.streaks` draws a
  star of 2, 4 or 6 points around what passes the bloom's threshold, into the
  bloom's own chain, so it needs bloom on.

`Apps/BlocksScene` is the worked example a game would follow: its view
assembles every block in passes it opens, with one shadow map or, with
`--cascades`, cascaded shadows over the whole field, and `SceneShaderSet.cpp`
lists its programs' D3D12 variants. It draws the scene at the resolution its
`ResolutionSetting` picks, through a `ScaledTarget`:

```cpp
scaledTarget.prepare(frame, resolution.update(frame.pixelSize()));

{
    auto pass = scaledTarget.beginScenePass(frame);
    // the scene, through the pipelines that draw into the frame
}

if (scaledTarget.isScaled())
{
    auto pass = frame.beginPass();
    scaledTarget.present(pass);
}
```

At full scale the scene pass is the frame's own, so nothing is copied.

## Compact exports

`Tools/blender/export_gltf.py` writes the full float32 export by default:
positions, normals, tangents, every UV set and vertex colour. Its options
make the `.glb` smaller for the web and phones:

| Option | What it does |
| --- | --- |
| `--no-tangents`, `--no-uvs`, `--no-vertex-colours` | Leave the attribute out (the importer still generates tangents for a normal-mapped material) |
| `--quantize` | `KHR_mesh_quantization`: integer positions on a grid per mesh (`--position-bits`, 8 to 16, default 16), 8-bit normals and tangents (`--normal-bits 16` for more), 16-bit UVs and colours that lie within 0 to 1 |
| `--meshopt` | `EXT_meshopt_compression`, through the meshoptimizer Blender 5 ships. With `--quantize`, the script packs the quantised data itself (octahedral filter for normals and tangents); alone, Blender's exporter packs the floats (exponential filter, 12 bits of mantissa) |

Quantised positions need a dequantising transform, so the node showing a
quantised mesh gets a child node, named `<parent>.quantized`, that holds the
mesh with that translation and uniform scale; the parent keeps its name,
extras and animation. A mesh that is skinned, has morph targets, is a
collision object, is in an `MSFT_lod` chain, or is shown by an
`EXT_mesh_gpu_instancing` node keeps float
positions (its normals, UVs and so on are still quantised), since its node's
transform cannot carry the scale. Everything else (materials, images,
animation, extras) is copied unchanged.

From C++, `BlendImportOptions::exportSettings` (`BlendExportSettings`) passes
the same options to the export `importBlend` runs, and the
`eacp_live_link` add-on has them in its panel.

Sizes for the "Cows In Love" barn (13,766 triangles, 28,830 vertices, in
seven materials, flat shaded, no UVs):

| Export | Bytes | gzip -9 |
| --- | ---: | ---: |
| The game's own blob (int16 positions, int8 face normals, u16 indices) | 338,338 | 153,369 |
| Full float32 | 780,484 | 143,321 |
| `--meshopt` | 273,860 | 53,524 |
| `--quantize` | 435,744 | 111,313 |
| `--quantize --meshopt` | 186,568 | 35,477 |
| `--quantize --position-bits 14 --meshopt` | 180,568 | 32,601 |
| gltfpack `-c`, for reference | 155,540 | 42,671 |

### What quantising moves

`--quantize` rounds, so a quantised model is close to the float export but
not equal to it. What drifts, and by how much:

- **Positions.** Each mesh gets its own grid, centred on its bounds, whose
  step is its largest extent / (2^bits − 2): extent / 65,534 at the default
  16 bits. A position moves by up to half a step on each axis: at most
  0.17 mm on the 22 m barn (a 0.34 mm step), as fine as the game's own
  blob. Each bit fewer doubles it: `--position-bits 14` moves a position up
  to 0.67 mm there, 8 bits up to 4.3 cm.
- **Where meshes meet.** Vertices that coincide inside one mesh still
  coincide, so a mesh stays closed. Two meshes round to two grids, though,
  so where separate objects meet (a wall and its roof, a door in its frame)
  a seam can open or overlap by up to a step. Join objects that must meet
  exactly into one mesh, or let them overlap slightly in Blender.
- **Against collision and code.** Collision meshes are never quantised, and
  markers, lights and cameras are nodes, which keep their float transforms.
  A visible mesh can therefore stand up to half a step off its collision
  volume, or off any number a game repeats in code (a floor height, a
  doorway's width): compare such numbers with a tolerance of a step, not
  exactly. The model's `bounds`, worked out from the decoded positions, move
  by up to half a step per side.
- **Normals and tangents.** 8 bits per component turns a normal by up to
  about 0.4°, which is enough that a flat-shaded face's normal is no longer
  exactly perpendicular to it (`--normal-bits 16` keeps it within a
  hundredth of a degree). This repository's tests hold a quantised normal
  within 2.6° of the float export's (cosine 0.999), and within 3.6° (0.998)
  once `--meshopt` packs it. Normals `MeshProcessing` works out from the
  positions move with the positions.
- **UVs and colours.** Only those wholly within 0 to 1 are quantised, to 16
  bits: within 1/131,070 of the texture, a thirtieth of a texel at 4096.
- **Edits move the whole mesh.** The grid follows the mesh's bounds, so an
  edit that changes them (a vertex moved outward, a part added) moves the
  centre and the step, and with them every vertex of that mesh by a fraction
  of a step: the re-exported `.glb` differs throughout, and renders compared
  against golden images may shift by a fraction of a pixel. Compare those
  with a tolerance.
- **It does not build up.** Every export starts again from the float source
  (the `.blend` or the generator), never from an earlier quantised `.glb`, so
  exporting again does not add error to error.

eacp's importer folds the dequantising child back into its parent
(`eacpDequantizesParentMesh` in the child's extras), baking the scale into
the decoded float positions, so the loaded model has the same nodes as the
float export: names, extras, markers and `findMarker` see the parent with
its mesh. The meshes of collision objects (a `collision` property, or the
`Collision` collection) go through untouched, neither quantised nor
compressed, so their volumes are bit for bit those of the float export.

## Normals

Blender's glTF exporter writes the corner normals Blender shades with, so a
flat-shaded face, a sharp edge, custom normals and the Smooth by Angle
modifier (applied with the other modifiers) come out as they look in
Blender: smooth where the artist smoothed, split where not.
`Assets/ShadingSampler.glb` (`Tools/blender/make_shading_sampler.py`) checks
each.

To change them at import, pass a `MeshProcessing` to `importGltf` (or set
`BlendImportOptions::meshes`):

```cpp
auto processing = EACPModels::MeshProcessing {};
processing.normals = EACPModels::NormalShading::SmoothByAngle; // or Flat
processing.smoothingAngleDegrees = 30.f;
processing.weldVertices = true;

auto result = EACPModels::importGltf("Prop.glb", processing);
```

`Flat` gives each triangle its face normal; `SmoothByAngle` averages, at each
corner, the faces meeting at its position whose normals are within the angle
of its own face's. Tangents a primitive had are generated again for the new
normals. `weldVertices` then merges vertices whose position, normal, tangent,
UVs, colour, skin and morph deltas all match within `weldTolerances`. The
same steps are free functions for a single `Primitive`
(`weldMatchingVertices`, `replaceNormalsWithFaceNormals`,
`replaceNormalsWithSmoothNormalsByAngle`), and `processMeshes` runs them over a
`Model`.

## glTF extensions

| Extension | Support |
| --- | --- |
| `KHR_materials_emissive_strength` | Full |
| `KHR_materials_unlit` | Full |
| `KHR_materials_ior` | Full |
| `KHR_materials_specular` | Factors and textures |
| `KHR_materials_clearcoat` | Factors, and the coat, roughness and normal textures |
| `KHR_materials_transmission` | Refracts the scene behind the surface; see the limits below |
| `KHR_materials_volume` | Thickness, attenuation colour and distance; see the limits below |
| `KHR_lights_punctual` | Point, spot and directional lights, with shadows |
| `KHR_texture_transform` | Per texture slot |
| `KHR_mesh_quantization` | 8 and 16-bit positions, texture coordinates, normals and tangents, morph targets included |
| `EXT_meshopt_compression`, `KHR_meshopt_compression` | Decoded at import; the `fallback` buffer is never loaded |
| `EXT_mesh_gpu_instancing` | Translation, rotation and scale per instance, drawn as GPU instances; custom attributes are ignored with a warning |
| `MSFT_lod` | Read into `Model::levelOfDetailChains`, with the `MSFT_screencoverage` thresholds in the node's extras; see [Levels of detail](#levels-of-detail) |
| `KHR_texture_basisu` | KTX2 images: Basis Universal (ETC1S, UASTC) transcoded by the channels their data format descriptor names, UASTC RRRG (a normal map's x and y) to BC5, UASTC RRR to BC4 and anything else to BC7 (UASTC HDR to BC6H), and BC1 to BC7 levels kept as they are, uncompressed or Zstandard/zlib supercompressed; uploaded compressed where the device has BC and decoded to RGBA8 on the CPU where it has not. The PNG or JPEG fallback is used where the KTX2 image cannot be read |
| `KHR_xmp`, `KHR_xmp_json_ld` | Ignored silently (metadata only) |
| `KHR_draco_mesh_compression`, `EXT_texture_webp` | Not supported: export without Draco, and with PNG or JPEG textures |

A file that requires any other extension fails to load with an "Unsupported
required extension" error. Any other extension a file only uses loads with an
"Ignored extension" warning.

### Material extension limitations

- **Transmission** refracts a blurred copy of the opaque scene drawn behind
  the surface, as glTF-Sample-Viewer does, so glass shows the objects and the
  sky behind it, rougher glass more blurred. Punctual lights pass through it
  with glTF-Sample-Viewer's approximation: a GGX lobe around the light's
  mirror image in the surface, so a light behind glass shows through it and
  a light in front makes rough glass glow. Opaque objects behind the glass
  that block a light are not taken into account; a light in front is
  shadowed as the glass surface is. When the scene is drawn into a caller's
  own render pass (`Renderer::drawScene`) there is no copy, and glass shows
  only the environment.
- **Volume** attenuates over the thickness factor and texture, scaled by the
  node's scale and that of its `EXT_mesh_gpu_instancing` instances.
- **Extension textures** (specular, clearcoat, transmission and thickness maps)
  share one texture array per material. Each map is resampled to the size of
  the largest, at most 2048 on a side, and sampled with linear filtering and
  repeat wrapping whatever the glTF sampler says.
- **Unlit** materials skip lighting, so their specular, clearcoat,
  transmission and volume layers have no effect.

## Levels of detail

A model can carry coarser stand-ins for its meshes, and a game picks one per
node by a detail share (1 the finest, 0.5 about half the triangles) or by how
much of the screen the model covers.

In Blender, an object named `<Name>_LOD1`, `<Name>_LOD2`, ... is a coarser
level of the object `<Name>` (or `<Name>_LOD0`), modelled by hand. For levels
made by Blender's Decimate modifier instead, give an object the custom
property `eacp_lod_ratios` (a list such as `[0.5, 0.25]`, or the text
`"0.5, 0.25"`), or export every mesh object without levels of its own with
`--lod-ratios`:

```bash
blender -b Scene.blend --python Tools/blender/export_gltf.py -- Scene.glb \
        --lod-ratios 0.5,0.25
```

`export_gltf.py` writes them as `MSFT_lod`: each level is a node left out of
the scene, listed finest first in its base node's `MSFT_lod.ids`, so a viewer
that knows nothing of levels draws the finest only. A level's mesh is drawn
at its base node's transform, so keep the levels' origins where the base's
is. An `eacp_lod_screen_coverage` custom property on every object of a chain
writes their thresholds to the base node's `extras.MSFT_screencoverage`.
Decimate copies are made for the export only, and not for objects with shape
keys, whose modifiers the glTF exporter cannot apply.

The loader keeps each chain in `Model::levelOfDetailChains`, every level
with its node, mesh, `detailShare` (its triangles over the finest's) and
screen coverage. `LevelOfDetail/LevelsOfDetail.h` chooses among them:

```cpp
auto mesh = EACPModels::chooseMeshForDetailShare(model, nodeIndex, 0.5f);

// Or point every chained scene node at its level, for a renderer that knows
// nothing of levels of detail; 1 brings the finest back.
EACPModels::showLevelsOfDetailForDetailShare(model, 0.75f);

// MSFT_screencoverage: -1 when the model is too small to draw at all.
auto coverage = EACPModels::estimateScreenCoverage(
    worldBounds, cameraPosition, verticalFieldOfView, aspectRatio);
auto level = EACPModels::chooseLevelForScreenCoverage(*chain, coverage);
```

A model without levels can get them at load time from meshoptimizer's
attribute-aware simplifier (`LevelOfDetail/MeshSimplification.h`), which
keeps open borders in place, keeps morph targets and skin weights, and stops
at `SimplificationSettings::maximumError` of the mesh's size:

```cpp
auto shares = std::array {0.75f, 0.5f};
EACPModels::generateLevelsOfDetail(model, shares);
```

The PBR renderer can make and choose levels by itself. A model uploaded with
`UploadSettings::coarserDetailShares` has every rigid primitive simplified to
those shares (`makeCoarserIndices`: new indices over the same vertices), and
each primitive and instance is drawn at the coarsest one that strays from the
finest by at most `RenderOptions::detailPixelError` pixels of the scene, or
`ShadowSettings::detailTexelError` texels of a shadow cascade (1 each; 0 draws
the finest):

```cpp
auto settings = EACPModels::Render::UploadSettings {};
settings.coarserDetailShares = {0.5f, 0.2f, 0.07f};
auto gpuModel = EACPModels::Render::GpuModel::upload(model, settings);
```

## Game data from Blender

A game can author its markers, collision and tuning values in Blender and
read them from the file, rather than copying numbers into code.
`Tools/blender/export_gltf.py` exports custom properties as glTF `extras`.

**Extras.** Every `Node`, `Mesh`, `Material` and `Scene` has `extras`, from
the custom properties of the Blender object, mesh data, material and scene,
and `Model::extras` is the asset's (`blenderVersion`). `Extras::json` is the
whole value, a `Miro::Json::Value`; `getString`, `getNumber`, `getBool` (a
number counts, nonzero being true), `getNumbers` and `getVec3` read one key
and are empty when it is missing or of another type.

**Markers.** Empties come through as nodes with nothing attached.
`findMarkers(model)` lists the default scene's (not cameras, lights, meshes,
skeletons or collision volumes), each a `Marker` with its name, node index,
world matrix, position, rotation, scale and extras, in file order.
`findMarkersWithPrefix(model, "Spot.")` keeps those whose names start with
the prefix, `findMarker(model, name)` places any scene node by name, and
`findNode(model, name)` returns a node's index (or -1). Positions are in glTF's Y-up
axes: Blender's (x, y, z) is (x, z, -y).

**Collision.** An object is a collision volume when it has a string custom
property `collision` naming its kind, or sits in a collection named
`Collision` (any case, nested collections included), which exports it with
`collision = "mesh"` unless it says otherwise; the export script adds that
property only while it exports, so the `.blend` is left as it was.

| `collision` | `CollisionShape` | Meant as |
| --- | --- | --- |
| `box` | `Box` | `box`: a cube, scaled and turned as needed |
| `sphere` | `Sphere` | `radius`, the box's largest half extent |
| `convex`, `convexHull`, `hull` | `ConvexHull` | a hull of `points` |
| `mesh`, `triangleMesh`, `trimesh` | `TriangleMesh` | `points` and `indices` |
| anything else (`ramp`, `trigger`) | `Custom` | the game's own; `kind` keeps the name |

The importer moves them into `Model::collisionVolumes`, in node order, in
world space at the scene's rest pose. Each `CollisionVolume` has every form,
whatever its kind: `box`, an `OrientedBox` (centre, half extents and rotation:
the mesh's bounds placed by the node, exact for a scaled and turned cube,
with `isAxisAligned()`, `axisAlignedBounds()` and `corner(i)`), `radius`,
the welded triangle mesh as `points` and `indices`, the node's `world`
matrix, `nodeIndex`, `name`, `kind` and the object's `extras` for flags of
the game's own (`floating`, `walkable`). An empty with a `collision`
property is the cube from -1 to 1 it draws at display size 1, placed by its
transform. A volume's mesh is not drawn and not in `Model::bounds`, and a
mesh no drawn node uses leaves `Model::meshes`, unless the object's
`collisionDrawn` property is true. The export script never generates levels
of detail for a collision object, and a collision-only node's `MSFT_lod`
levels go with its mesh. The `Collision` collection may be hidden
or excluded from the view layer; it exports all the same (Blender 5.3).

`Tools/blender/make_game_markers.py` builds `Assets/src/GameMarkers.blend`,
a small example of all three.

## Render resolution

`RenderOptions::renderScale` below 1 draws the scene at fewer pixels and
upscales it temporally to the view's. `RenderResolution`
(`EACPModelsRender/RenderResolution.h`) picks it: a fixed scale, or Auto,
which keeps each frame within a pixel budget (`renderPixelBudgetFor` the
device's quality, or `setPixelBudget` for a scene that needs fewer). It
steps through Auto, 100%, 75%, 67% and 50% with `cycle()`, takes the bench's
scale and describes what it draws ("Auto: 1707x960 (67%)").
`Controls::SettingsOverlay` (`eacp-models-ui`) puts it on screen: a
"Settings" button in the view's top left corner, inside the safe area, that
opens a panel with the choices, the size being drawn and the app's own
checkboxes. A view adopts both with two members and a call before it renders:

```cpp
RenderResolution resolution {quality};
Controls::SettingsOverlay settings {*this, resolution};

resolution.apply(options, frame.pixelSize());

settings.addToggle(
    "Ray tracing",
    [this] { return options.anyRayTracing(); },
    [this](bool on) { setRayTracing(on); });
```

The app calls `settings.refresh()` after a key changes something a checkbox
shows, and hides the overlay with `setVisible(false)` while timing frames;
`renderStill` leaves it out unless `StillSettings::withControls`. While it
upscales, a view has to draw continuously, since the upscaler gathers its
detail over several frames, so one that draws on demand follows the
resolution:

```cpp
settings.onResolutionChange = [this]
{ setContinuous(isPlaying() || resolution.upscales()); };
```

The upscaler antialiases by itself: below 100% the renderer draws the scene
with one sample a pixel whatever `RenderOptions::sampleCount` asks for, and
MSAA is back at 100%. Where eacp has no text to draw with, the overlay keeps
its interface and shows nothing, so an app needs no conditional.

`RenderResolution` is the blocks' `ResolutionSetting` with `apply()` and the
device's budget added. The overlay takes either, so a game that draws with the
blocks alone can show the same control over its own renderer.

## Frame times

Conservatory, SunkenTemple, Vault and RallyCockpit show what their latest 240
frames took, on every platform and in the browser: `Y`, the Settings panel's
"Frame times" checkbox or `--frame-times` turns the readout on. It gives the
frame rate, the average, median and 95th percentile of the interval between
frames and of the CPU's time building one, the GPU's time where the device
reports it, and the sizes drawn and shown. While it is on it also prints them
each time all 240 frames are new, to the terminal or the web page's output.
The interval follows the display: one at its refresh interval means "at least
this fast", and only a longer one compares two settings. A gap of over two
seconds, as while a tab is hidden, starts the timings again.

A web page takes command line options as `arg` parameters, one for each word:

```text
Conservatory.html?arg=--frame-times&arg=--no-rt&arg=--render-scale&arg=0.5
```

`--no-rt` starts without ray tracing and `--rt` with it, so that both can be
timed. Given neither, it is on where the device can afford it, but off at
`Reduced` quality (the web and phones) in Conservatory and RallyCockpit, whose
frames take about twice as long with it; `T` and the Settings panel still turn
it on. `--render-scale` holds the scale, which Auto would choose by the
output's size. In a desktop window `--size` (the Vault's `--width` and
`--height`) sets that size; a page's canvas fills the room the browser window
leaves it, so keep the window and its zoom the same between runs and check the
readout's output size. Conservatory's `--at 20 --hold` keeps the camera on one
view.

To add the readout to a view, give it a `Controls::FrameReadout`
(`eacp-models-ui`), whose header shows how; `FrameMonitor`
(`EACPModelsRender/Bench/FrameMonitor.h`) is the timing alone.

## Adaptive quality

At `Reduced` quality (the web, phones and software rasterizers) those four
demos lower what they draw while their frames come late, and raise it again
when there is room. The aim is 60 frames a second, or the display's rate where
that is slower, which is detected. The steps, one at a time:

1. 75%, 67%, then 50% of Auto's render scale, though never below a third of
   the output's.
2. Ray tracing off, where the app had it on. Unless that is taken back for not
   helping, as below, it stays off until someone turns it on.

Frames are late when, for about two seconds, they take on average over 6% more
time than that allows (under 57 a second at 60 Hz): missing refreshes regularly
counts, missing one now and then does not. Late frames lower it only when more
pixels are to blame. Where the device reports the GPU's time, that and the
CPU's say so; a slow pace with both waiting is the display's own. Where it does
not, as in some browsers, two steps that do not shorten the frames, and then the
lowest one, are taken back. A busy CPU lowers nothing, and steps still being
tried are taken back when it turns out to be the cause. So they are when someone
picks a resolution, switches ray tracing, resizes the window or turns this off
before they have shown that they help. Going up a step needs a GPU that spends
about half the time there is, or a display faster than 60 Hz that is kept up
with; otherwise it is tried after 30 steady seconds, undone at the
first late second, and tried again after twice as long each time. Loading,
stutters, hidden tabs and the frames after a change do not count, nor do those
still drawn as before while the pipelines for ray tracing on or off compile.

A choice wins: a resolution other than Auto, or ray tracing switched by a key
or the panel, is left alone. The Settings panel's "Adaptive quality" checkbox
and `--no-adaptive-quality` turn it off, and `--adaptive-quality` turns it on
at `Full` quality too. `--render-scale`, `--no-upscale`, `--rt`, `--no-rt` and
timed `--frames` runs start with it off, and a still or a sequence never
adapts. The frame times show its state, as "Adaptive 67%, on time (GPU)": the
share of Auto's scale, what holds the frames up, and whether the GPU's times or
only the display's tell. Each change is printed too.

`FrameReadout::adaptQuality` adds it to a view that has the readout and draws
continuously. `Render::AdaptiveQuality` maps the steps, and the blocks'
`QualityGovernor` decides; a game gives it its own levels and each frame's
`FrameTimes`.

## Demo apps

Each app opens models given on the command line, picked with `O` or dropped
on its window. Drag to orbit, shift-drag or right-drag to pan, scroll or pinch
to zoom, `R` to frame the model. The apps are demos only: the test suites
cover the libraries, not the apps.

Every app has a Settings button in its top left corner that
sets the [render resolution](#render-resolution) and the app's heaviest
effects, such as ray tracing; `U` steps through the resolutions. They start on
Auto, which draws a window of up to 2560 x 1440 pixels in full and a larger one
(or, at `Reduced` quality in the apps that use the PBR renderer, one larger
than 1280 x 720) at about that many, upscaled. `--still out.png` draws any of them off-screen, `--settings-open`
with the panel in the picture; `--size 1920x1080` and `--render-scale 0.5` set
the picture's size and scale (the Vault takes `--width` and `--height`).

- **Viewer**: any `.glb`, `.gltf`, `.obj` or `.blend`, with an `.hdr`
  environment. Every model it opens reloads when the file changes, and
  `--live-link` follows the `Tools/blender/eacp_live_link.py` Blender add-on,
  which exports on every save. Keys: `S` shadows, `B` sky or clear
  background, `L` unlit, `T` tonemapper, `G` bloom, `A` temporal
  antialiasing, `E` auto-exposure, `=`/`-` exposure, `Space` play or pause,
  `N` next clip.
- **MaterialShowcase**: a metallic × roughness grid of spheres, and a gallery
  of the `KHR_materials_*` extensions: one column each for emissive_strength,
  unlit, ior, specular, clearcoat, transmission and volume, each sweeping its
  main parameter from the bottom row to the top. `G` shows the grid, `X` the
  gallery (`--extensions` starts there), `N` steps through the grid, the
  gallery and every model opened. `E` cycles the environments (Studio, White
  furnace and any `.hdr` opened), `I` turns the environment light off and on,
  `B` sky, `T` tonemapper, `=`/`-` exposure.
- **AnimatedCharacter**: a skinned or morphing model's clips. `1`–`9` pick a
  clip, `[`/`]` crossfade to the previous or next one, `C` back to the last,
  `Space` play or pause, arrows scrub and change speed, `L` looping, `K` the
  skeleton overlay.
- **LitScene**: `Assets/LitRoom.glb`, a Blender-built room lit by a sun, a
  spot and a point light with shadows, flown through by its glTF camera.
  `F` the fly-through, `S` shadows, `1`–`9` a light's shadow, `E` the
  environment light, `Space` play or pause.
- **ClockworkWorkshop**: a cinematic loop through an inventor's workshop at
  night, `Assets/Workshop.glb`, which `Assets/src/Workshop.py` generates
  through `blender_export_assets` (a build with Blender exports it again
  when the script changes) and the app embeds. Moonlight through a tall
  window (cascaded shadows), a brass desk lamp (a spot) and candles (one
  point light shadowed, all flickering) light a brass orrery whose rings and
  planets turn at their own rates, a crank-driven gear train whose gears
  mesh tooth for tooth, a mechanical bird skinned to seven bones that dozes,
  wakes, flaps and settles, bellows breathing on a morph target, a
  long-case clock, a glass bell jar over a balance wheel and coloured potion
  bottles (transmission and volume), and shelves of shared book and jar
  meshes. Everything moves on one 60 s clip that loops seamlessly, and the
  glTF camera flies one closed path twice in it, 30 s a pass, past the
  orrery, the bell jar, the bird (which wakes and flaps as the camera
  arrives on each pass) and the gear train, lit by a dim night environment
  (`makeNightEnvironment`). Bloom is on (`RenderOptions::bloom`, added above
  a threshold of 8), so the candle flames, the lamp bulb and the orrery's
  sun, whose emission is strong enough to carry it, glow warmly while the
  lamp-lit desk and the dark corners stay clean. Ray-traced reflections
  (the brass and the glass), shadows and ambient
  occlusion reaching 0.35 m are on, denoised by temporal antialiasing, at
  the tier `qualityForThisDevice` picks (`enableRayTracedLighting`),
  except on a software rasteriser (`rayTracingIsAffordable`), where they
  start off, the scene multisampled without temporal antialiasing, and `T`
  turns them on.
  `Space` pause, `F` the
  fly-through or an orbit camera (`FlyThroughCamera`, which LitScene
  shares), `S` shadows, `G` bloom, `A` temporal antialiasing, `T` ray
  tracing, `=`/`-` exposure. `--bench` prints the time an off-screen frame takes, read back.
- **Conservatory**: the flagship, a Victorian iron-and-glass palm house at
  blue hour, `Assets/Conservatory.glb`, which `Assets/src/Conservatory.py`
  generates (as the Vault, with `basisu`; quantized and meshopt-compressed)
  and the app embeds: about seven and a half million triangles of
  cast iron, a glazed vault, an encaustic tile floor and a pool with a
  tiered fountain, lit by nine swaying lanterns, the glowing doorway and a
  cool sky (`makeBlueHourEnvironment`), with moonlight breaking through a
  gapped layer of cloud (`CloudGaps`, above the house and single-sided, so
  only its shadow shows) into separate shafts. The web and phones embed a
  lighter export of the same scene, `Assets/ConservatoryLight.glb`
  (`CONSERVATORY_LIGHT_ASSET` embeds it elsewhere): textures of half the size
  and simpler leaves and ironwork, about 1.7 million triangles. A 128 s tour (`CameraPath`, a
  closed curve through its points) starts on the file's camera and visits
  the cafe table, the koi, the potting bench, orchids, the sundial, the
  birdcage, a lantern and the gallery's scrollwork, pulling focus as it
  goes. Ray-traced reflections,
  shadows, ambient occlusion and one-bounce global illumination
  (`enableRayTracedLighting`) light it over temporal antialiasing,
  auto-exposure, a blue-hour grade, bloom, haze, light shafts and depth of
  field, and `RenderOptions::particles` adds fireflies over the planter
  beds, dust in the vault and the fountain's mist, in boxes found from the
  model's named nodes. `RenderOptions::water` ripples the pool, with rings
  where the fountain drips, and casts moving caustics on its floor. The
  quality tier follows the device, as the Vault's does; at `Reduced` ray
  tracing starts off, and the lantern's shadow map draws three of its six
  faces a frame and the sun's far cascade every fourth. Auto resolution
  draws at most about 1600 x 900 while ray tracing is on and the quality's budget while it is
  off. `Space` pause, `F` the tour or an orbit camera kept
  inside the nave (a drag orbits, a double click or double tap returns to
  the tour), `V` the file's own view, `1`–`9` a stop of the tour, `T` ray
  tracing, `I` global illumination, `P` particles, `S` shadows, `G` bloom,
  `A` temporal antialiasing, `E` auto-exposure, `C` colour grading, `H` the
  haze and light shafts, `D` depth of field, `L` the lens's vignette,
  aberration, streaks and grain, `W` the water, `=`/`-` exposure. `--settings-open` starts with the panel
  open. `--still out.png --at 20` draws the tour's 20th second
  off-screen and writes it (`renderStill`, which RallyCockpit shares), and
  `--frames 600` times that many frames in the window (`FrameBench`, which
  the Vault and Raceway share) and prints each GPU pass and the draws culled;
  `--hold` keeps the camera at `--at` meanwhile, to time one view. With
  `--bench-offscreen`, which needs `--frames`, those three time without a
  window, at a size that may be larger than the display (`runBenchedApp`;
  the Vault takes it as `--width` and `--height`). `--sequence
  frames --size 3840x2160` renders the whole tour off-screen into numbered
  PNGs, a fixed 1/60 s apart however long each takes (`renderSequence`;
  `--fps`, `--from`, `--to` and `--settle` set the rest), at 100% render
  scale unless `--render-scale` says otherwise, ready for `ffmpeg -framerate
  60 -i frames/frame_%06d.png`.
- **Vault**: a 36 s cinematic loop through a collector's
  vault at night, `Assets/Vault.glb`, which `Assets/src/Vault.py`
  generates and the app embeds on every platform. Five exhibits each show
  one of the layered materials: a car-paint sculpture (metallic flakes
  under clearcoat), a large 153-facet diamond (dispersion) on a black
  pedestal in a glass vitrine, a brushed-steel watch (anisotropy), a
  beetle beside a soap film (iridescence) and a jade lantern (diffuse
  transmission). A rectangular ceiling panel (an LTC rect light, from the
  node's `eacpRectLight` extras) lights the vitrine, a smaller light box
  gives the soap film something bright to reflect, spotlights with soft
  shadows (each light's `shadowRadius`) the exhibits, and a neon sign
  glows on the back wall. Every surface's textures (albedo, normal, ORM,
  height) are baked by the generator and stored as Basis Universal KTX2
  (`KHR_texture_basisu`, required: ETC1S albedo, UASTC normals marked
  two-channel, UASTC with rate-distortion optimisation and Zstandard for
  ORM and height, full mip chains), encoded with `basisu` (so exporting
  the vault needs it as well as Blender; see `ENCODERS` below) and
  transcoded on load to BC7, BC5 for the normals and BC4 for the height
  maps, sampled anisotropically. It draws with everything the renderer has on:
  temporal antialiasing, auto-exposure under an exposure compensation
  that keeps it night, colour grading (cool shadows, warm highlights),
  bloom, multiscatter specular and shadows, and the ray-traced effects
  (`enableRayTracedEffects`): reflections in the marble floor and the
  vitrine, ray-traced shadows (the ceiling panel's included) and ambient
  occlusion, light shafts in a faint haze under the sculpture's spot, and a
  gentle depth of field (50 mm at f/4) that the fly-through focuses on the
  exhibit in the middle of the picture, pulling focus as the camera turns;
  the orbit camera keeps everything sharp. A reflection probe above the
  vitrine (`vaultReflectionProbe`) gives marble, brass and glass the room to
  reflect while ray tracing is off, in place of the night sky; it is captured
  when first needed. Settings turns it off, and so does `--no-probe`, for a
  `--still` as well. The renderer's
  `qualityForThisDevice` (`DeviceQuality.h`) picks a quality
  tier per platform (full on desktops; reduced, with smaller shadow maps,
  a shorter bloom chain and the `Reduced` ray tracing tier, on the web,
  phones and software rasterizers). `Space` pause, `F` the fly-through or
  an orbit camera (a drag orbits, a double click or double tap returns to
  the fly-through), `1`–`6` an exhibit close up, `R` the whole vault, `S`
  shadows, `G` bloom, `A` temporal antialiasing, `E` auto-exposure, `C`
  colour grading, `T` ray tracing, `H` the haze, `D` depth of field,
  `=`/`-` exposure. `--bench` prints
  the time importing the vault and an off-screen frame take.
- **SunkenTemple**: a flooded jungle temple through a minute-long day (dawn,
  a storm, dusk, a moonlit night) under a live `Atmosphere`, over water with
  ripples and caustics, seen along a looping flight that dips under it. Rain
  rings the pool, splashes off the stone, darkens it and fills puddles that
  last the night; lightning flickers over it (at most two flashes in any
  second); the wind that slants the rain sways the plants; the guardian pours
  a waterfall, fires burn in the braziers, and mist, leaves and fireflies
  come and go with the hour. `Assets/src/SunkenTemple.py` generates it, with
  `SunkenTemplePlants.py`. The web and phones embed a lighter export of the
  same scene, `Assets/SunkenTempleLight.glb` (`SUNKEN_TEMPLE_LIGHT_ASSET`
  embeds it elsewhere): textures of half the size, fewer plants and coarser
  carvings. Drag on the water to ripple it and anywhere else to orbit; a
  double click returns to the flight. `1`–`4` jump to the dawn, storm, dusk
  and night, `Space` stops the hour, `F` switches cameras, `R` reframes, and
  the other keys are the Vault's (`H` is the mist, which the Settings button
  also turns on and off). `--still out.png --time 40` renders a picture without a window
  (`--frames` to advance first, `--sequence 8` to write the last eight too,
  `--size WxH`, `--orbit`, `--stir` for a drag on the water, `--hour 47` for
  another time's light and weather, `--rt`, `--no-rt`, `--reduced` for the web's and
  phones' settings), `--bench` times frames through the loop, and
  `--check-flight` measures how close the camera comes to the stone.
- **Raceway**: a GT race in the last hour of sun, a 42 s lap of a fictional
  1.7 km circuit that loops without a seam and plays by itself: nothing
  steers it but the camera. Twelve cars, three original designs in four
  liveries each, brake, slide and ride the kerbs past a stadium of almost
  14,000 spectators, the two in front trading the lead. Every team, sponsor
  and maker is invented. `Assets/src/RacewayCircuit.py` generates the circuit, with
  `RacewayStadium.py`, and `Assets/src/RacewayCars.py` the cars, with
  `RacewayCarB.py` and `RacewayCarC.py` (as the Vault, with `basisu`;
  quantized and meshopt-compressed). The app embeds both files and joins them
  with `appendModel`; the web and phones embed lighter exports of the same
  race, `Assets/RacewayCircuitLight.glb` and `Assets/RacewayCarsLight.glb`
  (`RACEWAY_LIGHT_ASSET` embeds them elsewhere): smaller textures, simpler
  cars, two thirds of the crowd and thinner plants. A replay's cameras cut
  through twelve shots, among them the braking into the hairpin, a crane, a
  helicopter, a kerb, a wheel arch, a bumper and the finish line, each with
  its own lens and focus. Tyre smoke, sparks, kerb dust, scraps of rubber
  and exhaust flames are born where the cars throw them off
  (`ParticleEmitter::bear`), skid marks build up over the lap
  (`RenderOptions::surfaceMarks`), headlamps light the road, brake lamps
  glow behind and discs glow when hot. It is drawn under a live
  `Atmosphere` with temporal antialiasing, auto-exposure, a grade, bloom,
  haze, depth of field and motion blur from a shutter that stays open as
  long at any frame rate, and the crowd and far cars in coarser
  [levels of detail](#levels-of-detail). `--quality` is `Performance` (no
  ray tracing), `High` (ray-traced reflections and ambient occlusion) or
  `Ultra` (the same traced finer); without it the device decides between the
  first two. Auto resolution draws at most about 1600 x 900, 1920 x 1080 and
  2560 x 1440 pixels in them; the web, phones and software rasterizers keep to
  about 1280 x 720 and the `Mobile` ray tracing tier. `Space` pause, `C` the replay, a chase, an
  onboard or a free camera (a drag takes the free one, a double click or
  double tap returns to the replay; `--camera Automatic`, `Chase`, `Onboard`
  or `Free` starts there), `1`–`9` and `0` one of the first ten shots,
  `Left`/`Right` the shot before or after, `T` ray tracing, `S` shadows,
  `G` bloom, `A` temporal antialiasing, `E` auto-exposure, `D` depth of field, `M` motion blur, `H` the haze, `L` the
  lens's vignette, aberration and grain, `=`/`-` exposure. `--still out.png
  --at 20` draws the lap's 20th second off-screen, `--sequence frames --size
  3840x2160` the whole lap into numbered PNGs, with the Conservatory's
  options, and `--frames 600` times that many frames in the window, or off it
  with the Conservatory's `--bench-offscreen`.
- **Overclock**: a martial-arts fight that loops every 90 s without a seam and
  plays by itself. Vesper, a street courier, meets one of the Wardens, masked
  guards in quilted tunics, in a market street after rain; they throw each
  other into the walls and through the crates, the other Wardens join in with
  batons while time slows, and it ends one against one, where it began. Now and
  then a sphere growing from the fight turns the street into a world of glowing
  circuitry (the blocks' `CircuitWorld`) and back. The characters, the street
  and its shops are invented. `Assets/src/OverclockStreet.py` generates the
  street with the Raceway's helpers (as the Vault, with `basisu`; quantized
  and meshopt-compressed), `OverclockVesper.py` and `OverclockWarden.py` the
  fighters, on two plain bodies kept beside them
  ([Assets/LICENSE.md](Assets/LICENSE.md)), and `OverclockBaton.py` the baton.
  The app embeds the four files; the web and phones embed lighter exports of
  the street and the fighters, `Assets/OverclockStreetLight.glb`,
  `OverclockVesperLight.glb` and `OverclockWardenLight.glb`
  (`OVERCLOCK_LIGHT_ASSET` embeds them elsewhere): smaller textures, fewer
  curls and plainer houses past the street's ends, with the same fight. They
  draw at `Performance`, at about 1280 x 720, lowered further while frames come
  late. The fight is keyed
  in code with the library's `MotionKeys`, `Footwork`, `PoseShaper` and
  `TimeCurve`, and `--check-moves` prints how close its contacts are and how
  still its feet stand. `--captured` plays the first seconds of a version made
  of motion capture instead, and `--rehearse` single takes. Those are in
  `Assets/OverclockMoves.glb`, which comes with the app on every platform and
  which `OverclockMoves.py` makes. The data used in this project was obtained
  from mocap.cs.cmu.edu. The database was created with funding from NSF
  EIA-0196217. It may not be resold directly, even converted
  ([Assets/LICENSE.md](Assets/LICENSE.md)). Moving cameras cut through 28 shots, each with its own
  lens and focus, under a live `Atmosphere` with temporal antialiasing,
  auto-exposure, a grade, bloom, haze, depth of field and motion blur.
  `--quality` is `Performance`, `High` (adds `ScreenOcclusion`) or `Ultra`
  (larger shadow maps); without it the device decides between the first two.
  None of them traces rays. Auto resolution draws at most about 1600 x 900,
  1920 x 1080 and 2560 x 1440 pixels in them. `Space` pause, `1`–`9` one of the
  first nine shots, `Left`/`Right` the shot before or after, `C` a free camera
  and back (a drag takes it, a double click or double tap returns), `S`
  shadows, `G` bloom, `D` depth of field, `M` motion blur, `H` the haze, `U`
  the resolution. `--still out.png --at 6` draws the loop's sixth second
  off-screen, `--sequence frames` the whole loop into numbered PNGs, and
  `--frames 600` times that many frames, as in the Raceway.
- **Human**: a realistic woman stands, breathes, looks about and walks round a
  softly lit studio, in a loop of about 67 s. Her clips are motion captured;
  `HumanPerformer` blends them, keeps her planted feet still and adds breath,
  shifts of the weight, a gaze, blinks, fingers and hair that swings. Skin,
  eyes and hair have shading of their own, with light that spreads under the
  skin. [docs/human.md](docs/human.md) shows how to put her, or a person of
  your own, in an app. `Assets/src/HumanBase.py` and the scripts beside it
  generate her, and `HumanMoves.py` her clips from the 100STYLE dataset, which
  is CC BY 4.0: an app that ships `HumanMoves.glb` has to credit it
  ([Assets/LICENSE.md](Assets/LICENSE.md)). The app embeds both files and opens
  no others; the web and phones embed a lighter export of her,
  `Assets/HumanLight.glb` (`HUMAN_LIGHT_ASSET` embeds it elsewhere). `C` goes from the loop's own cuts to each camera in turn (full
  body, portrait, three-quarter, feet) and back, `Space` pause, `R` start over,
  `1` breathing, `2` gaze, `3` hands and `4` hair on or off, `U` the
  resolution. Drag to look at her from any side and use the wheel or a pinch to
  zoom; the camera stays with her as she walks, until `C`, the Camera button or a
  double click returns to the shots. `--camera portrait` holds a camera (`cuts`,
  `body`, `portrait`, `three-quarter` or `feet`), `--at 30` starts at that second, and
  `--no-breathing`, `--no-gaze`, `--no-hands`, `--no-hair` and
  `--no-skin-spread` start without one thing each. `--no-dof`, `--no-taa` and
  `--no-shadows` draw without depth of field, temporal antialiasing or shadow
  maps. `--still out.png` draws a picture off-screen, `--sequence frames` the
  whole loop into numbered PNGs, `--bench 600` times that many frames, and
  `--report` prints how still her feet stand and how her knees bend.
- **BlocksScene**: a scene built from `eacp-models-blocks` rather than
  opened from a file: instanced cubes and spheres on a ground, shadowed,
  hazed and under a gradient sky, with the camera turning round it.
  `--cascades` shadows the whole field with cascaded shadows. Below 100% it
  upscales each frame by itself with the blocks' `ScaledTarget`. Built without
  the PBR renderer it has no Settings button or `--still`, and `U` still
  changes the resolution.

The apps also build for the web (Emscripten and WebGPU), where files come in
through the browser's chooser and drops on the canvas, and for iOS and
Android. On those three each carries its default model inside the app (the
Viewer `Assets/MultiMaterial.glb`, LitScene the room, AnimatedCharacter
`Assets/TwoBoneRig.glb`, ClockworkWorkshop the workshop, Conservatory the
palm house, Vault the vault, SunkenTemple the temple, Raceway the circuit
and its cars, Overclock the street and its fighters and Human the woman,
`Assets/HumanLight.glb` here and `Assets/Human.glb` on desktops, with
`Assets/HumanMoves.glb`, on every platform).
On a touch screen one finger orbits, a double tap
frames the model, and two fingers pinch to zoom and drag to pan.

On the web `cmake --build build-web --target web-pages` writes each demo as
one self-contained page, `<build>/WebPages/<App>.html`, with its wasm, its
script and its models inside; it opens from any static host or straight from
the file. Beside them `index.html` is a gallery of the demos over their stills
(`CMake/WebPages/PageIndex.html`), whose order and text are in
`Assets/web/gallery.json`. Build it Release: a Debug
page is around 100 MB, a Release one 8 to 40. Each page opens on a loading
screen (`CMake/WebPages/LoadingScreen.html`) that follows the download, over
`Assets/web/stills/<App>.jpg` when there is one, and fades out once the app
draws; an app can report its own loading to it through
`globalThis.eacpLoading({progress, label, done})`. Each push to `main` publishes them to the repository's
GitHub Pages (the `Web pages` job in `.github/workflows/build.yml`).
`eacp_models_web_single_page(<target>)` (`CMake/WebPages.cmake`, called for
every demo in `Apps/CMakeLists.txt`) makes each one: it puts the `.js` eacp
writes, linked `-sSINGLE_FILE=1` (`EACP_WEB_SINGLE_FILE`, on by default),
inside the page eacp writes beside it.

Both come from the libraries, for apps of your own:
`EACPModels::Render::TouchNavigable<View>` (`Input/TouchNavigation.h`)
gives a view those touch gestures wherever touch is the primary pointer, and
`EACPModels::bundledAssetFile(name)` (`Files/BundledAssets.h`) returns a
path to a file the app carries, written out to the app's cache.
`bundledAssetBytes(name)` gives its bytes where they lie in the app, writing
nothing (they last as long as the program), and `importBundledGltf(name)`
imports a bundled `.glb` straight from them:

```cpp
auto room = EACPModels::importBundledGltf("LitRoom.glb");
auto bytes = EACPModels::bundledAssetBytes("LitRoom.glb");
auto provenance = EACPModels::readAssetProvenance(*bytes);
```

A `.gltf` that names other files has no folder to find them in that way:
bundle it as a `.glb`, or open it through `bundledAssetFile`. Adding the
library defines the CMake function that bundles such files:

```cmake
# Only on iOS, Android and the web, unless ALL_PLATFORMS is given.
eacp_models_bundle_assets(MyApp DIRECTORY "${PROJECT_SOURCE_DIR}/Assets"
        FILES Scene.glb)
```

## Exporting at build time

A project that commits its exported models, so that building never needs
Blender, can still export them from their sources whenever Blender is
there. Adding the library defines `blender_export_assets`:

```cmake
blender_export_assets(MyGame
        DIRECTORY "${PROJECT_SOURCE_DIR}/Art"
        SOURCES Barn.py Cow.blend
        DEPENDS meshkit.py
        OUTPUT_DIR "${PROJECT_SOURCE_DIR}/Resources"
        EMBED)

# Where the project defines its tests:
blender_add_export_freshness_tests(MyGame)
```

- A source is a `.blend`, or a `.py` generator script that builds its scene
  with `bpy`. A generator runs in Blender's empty scene and the exporter
  writes out whatever it built; the arguments after `--` are the
  exporter's, not the generator's.
- Where Blender is found, each source becomes `<name>.glb` in the build tree
  through `Tools/blender/export_gltf.py`, and is copied over the committed
  one in `OUTPUT_DIR`, ready to commit. Where it is not, the committed `.glb`
  is used as it is, and configuring fails only if there is none.
- The export runs again only when a source, a file in `DEPENDS` (modules a
  generator imports, textures a `.blend` links), the export script or
  `OPTIONS` (arguments to `export_gltf.py`, such as `--selected-only`)
  change. Even then Blender runs only when neither copy records what an
  export would record now, so a fresh checkout with current committed files
  never starts it.
- `EMBED` embeds the `.glb` files in the target on every platform, read
  back with `EACPModels::bundledAssetBytes("<name>.glb")` or
  `importBundledGltf("<name>.glb")`, with no file written, or as a file with
  `bundledAssetFile("<name>.glb")`.
  `OUTPUT_VARIABLE <var>` gives the paths of the `.glb` files the build uses.
- Blender is found as `EACPModels::findBlender` finds it when opening a
  `.blend`: the `BLENDER_EXECUTABLE` cache variable (the `explicitPath`),
  else the `EACP_MODELS_BLENDER` environment variable, either of which
  may name a `Blender.app`, else `blender` on `PATH`, else the installers'
  locations. A path that is named but missing is not found and never falls
  through to another Blender: the build uses the committed files and says
  so. `-DEACP_MODELS_EXPORT_ASSETS=OFF` uses the committed files even
  where Blender is found.
- `OPTIONS` are `export_gltf.py`'s own arguments, passed as given: the same
  ones `BlendImportOptions::exportSettings` produces (`--no-tangents`,
  `--no-uvs`, `--no-vertex-colours`, `--quantize`, `--position-bits <n>`,
  `--normal-bits <n>`, `--meshopt`) and `--lod-ratios <ratios>` or
  `--selected-only`. They are recorded as given, so changing any of them,
  or writing the same one differently, exports again and makes a committed
  file stale.
- `ENCODERS basisu` says the generator also runs Basis Universal's `basisu`
  encoder (as `Assets/src/Vault.py` does for its KTX2 textures), at the
  release `CMake/Basisu.cmake` pins, the one the loader transcodes with
  (v2_50, `basisu` 2.50.0). It is not built with the project:
  `cmake -P Tools/basisu/BuildBasisu.cmake` builds it once per machine
  into `~/.local/share/eacp-models/basisu-v2_50/bin/basisu`
  (`%LOCALAPPDATA%\eacp-models\basisu-v2_50\bin\basisu.exe` on Windows).
  It is found as the `BASISU_EXECUTABLE` cache variable, else the
  `EACP_MODELS_BASISU` environment variable, else that location, else
  `basisu` on `PATH`, and must report the pinned version; the generator
  gets it as `EACP_MODELS_BASISU`. Where it is not found the committed
  `.glb` is used, as where Blender is not.

### Provenance and stale assets

Each export records in `asset.extras.eacpProvenance`:

| Field | |
| --- | --- |
| `formatVersion` | 1 |
| `source`, `sourceKind` | the source's file name; `blend` or `generator` |
| `sourceSha256` | the source's SHA-256 |
| `dependenciesSha256` | SHA-256 of a `<name> <SHA-256>` line per `DEPENDS` file, in order; empty for none |
| `exportScriptSha256` | the SHA-256 of `export_gltf.py` |
| `options` | the `OPTIONS` given |
| `encoders` | `<tool> <version>` per `ENCODERS` entry, as `basisu 2.50.0`; absent for none |
| `blenderVersion` | the Blender that exported it |

Text files (`.py`, `.txt`, `.json`, `.c`, `.cc`, `.cpp`, `.h`, `.hpp`,
`.cmake`) are hashed with CRLF read as LF, so a Windows checkout hashes as
the commit does; other files are hashed as their bytes.

`blender_add_export_freshness_tests(<target> [CHECK_EXPORTER])` registers,
for each committed `.glb` that `blender_export_assets(<target> ...)` calls
before it exported (those with an `OUTPUT_DIR`), a ctest entry,
`BlenderAssetFreshness.<target>.<name>`, that needs no Blender and fails
when the `.glb` does not record its source's, dependencies' and options'
current hashes and its encoders' pinned versions, saying which differ. It is a call of its own so that the
tests are registered where the project defines its tests (after
`enable_testing()`, under the project's own tests option), while the export
can stay beside the library or app that embeds the assets: a library that
exports its assets then adds no tests to a project that uses it. The export
call's `FRESHNESS_TEST` keyword still registers the same tests at once, in
the calling directory, for existing callers.

`blender_add_asset_freshness_test(NAME <test> ASSET <glb> SOURCE <file>
[DEPENDS ...] [OPTIONS ...] [ENCODERS ...] [CHECK_EXPORTER])` registers one
directly.
`CHECK_EXPORTER` also fails a test when `export_gltf.py` has changed since,
which is off by default so that updating this library does not fail a
project's tests before its assets are exported again.

At run time, `EACPModels::readAssetProvenance(file or bytes)`
(`Files/AssetProvenance.h`) reads the record back from a `.glb` or `.gltf`,
and `computeAssetSourceSha256(file)` hashes a source the same way.

## Building

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```

CPM fetches eacp from the `develop` branch. Pass
`-DCPM_eacp_SOURCE=$HOME/Code/eacp` to build against a local checkout instead.

Tests fetch pinned Khronos glTF sample models (CC0 and CC-BY 4.0 only) by
default. CMake verifies their hashes and writes the credits and licenses to
`build/Tests/Assets/ATTRIBUTION.md`. Pass
`-DEACP_MODELS_FETCH_SAMPLE_ASSETS=OFF` to skip these downloads and tests.
With `CPM_SOURCE_CACHE` set, the files are also kept there, in
`khronos-samples`, so another build tree does not download them again.

The slow tests, mostly the ones that render, are labelled `nightly`. CI
leaves them out of pushes and pull requests and runs them every night:

```bash
ctest --test-dir build -LE nightly   # what a push or pull request runs
ctest --test-dir build -L nightly    # only the nightly tests
```

A game that draws with `eacp-models-blocks` or a renderer of its own can
pass `-DEACP_MODELS_BUILD_RENDER=OFF` to leave out
`eacp-models-render`, the PBR renderer, with the demos and the test suite
that use it. `eacp-models`, `eacp-models-blocks`, `BlocksScene` and
their tests still build.

Render tests compare against golden images per backend in `Tests/Goldens/`.
Run them with `EACP_MODELS_UPDATE_GOLDENS=1` to rewrite the goldens.
`EACPModelsBlocksTests` checks the blocks on the CPU and renders
BlocksScene's scene, skipping the renders without a GPU; it writes its
images to `build/Tests/GoldenOutput/Blocks/`.

### iOS

```bash
cmake -G Xcode -B build-ios -DCMAKE_SYSTEM_NAME=iOS \
      -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
      -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO -DEACP_UNITY_BUILD=OFF
cmake --build build-ios --config Debug -- -sdk iphonesimulator
```

Leave out `CMAKE_OSX_SYSROOT` and pass `-sdk iphoneos` for a device. The test
suites are apps too, which the simulator runs, reading the assets from the
source and build trees:

```bash
xcrun simctl install booted build-ios/Tests/Debug-iphonesimulator/EACPModelsTests.app
xcrun simctl launch --console-pty booted com.eacpmodels.tests
```

`EACPModelsRenderTests` is `com.eacpmodels.rendertests`.

### Android

```bash
cmake -G Ninja -B build-android -DCMAKE_SYSTEM_NAME=Android \
      -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF
cmake --build build-android
```

With no toolchain file given, `CMake/AndroidToolchain.cmake` takes the NDK
`EACP_ANDROID_NDK_VERSION` names, else `$ANDROID_NDK_HOME`, else the newest in
the SDK (`$ANDROID_HOME`, else Android Studio's). The configure writes an
Android Studio project, one module per app, into
`build-android/AndroidStudio`; open it in Studio, or build the APKs with
`./gradlew assembleDebug` there (`-DEACP_ANDROID_ABIS=arm64-v8a` builds one
ABI rather than two). `RunEACPModelsTestsOnAndroid` and
`RunEACPModelsRenderTestsOnAndroid` push a suite and the files it reads
to the device or emulator `adb` reaches and run it there:

```bash
cmake --build build-android --target RunEACPModelsTestsOnAndroid
```

## Import dependencies

CPM fetches pinned revisions from `CMake/ImportDependencies.cmake`. These are
private to `eacp-models`.

- [cgltf](https://github.com/jkuhlmann/cgltf) (MIT) parses glTF and GLB.
- [stb_image](https://github.com/nothings/stb) (public domain or MIT) provides
  PNG, JPEG and Radiance HDR decoding. Its functions have internal linkage so
  the loader can coexist with eacp's image codec on Linux and the web.
- [MikkTSpace](https://github.com/mmikk/MikkTSpace) (zlib) generates tangent
  frames for normal mapping.
- [meshoptimizer](https://github.com/zeux/meshoptimizer) v1.3 (MIT) decodes
  `EXT_meshopt_compression` and `KHR_meshopt_compression` buffer views, and
  simplifies meshes into levels of detail. Only its decoder, simplifier and
  allocator sources are compiled, into the static library.

For local sources, set `CPM_cgltf_SOURCE`, `CPM_stb_SOURCE`,
`CPM_mikktspace_SOURCE` or `CPM_meshoptimizer_SOURCE` to the corresponding
checkout path at configure time.
