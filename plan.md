# Flagship demo: "Raceway", a looping GT race replay

## Raceway: current state (2026-12-23)
- **Everything is on the branch `raceway`, in a pull request against `main`**, on top of f2691a2. About 100 files: `Apps/Raceway`, the `Raceway*` generators and `.glb` files, library features with tests, README, `Assets/LICENSE.md`, CLAUDE.md.
- The request: a demo in the style of Gran Turismo 7, a continuous rendered race, as detailed as possible (cars, stadium, road interaction). No gameplay, no audio. All cars, teams, sponsors and the circuit are fictional.
- The demo is complete. **One tree (c7bba00c) built and passed all 902 tests on studio, linux and win** (338 + 257 + 307). Changed since: the D3D12 variants and the Blender test fix, tested on win (the test fix on linux too), and docs.
- All four Raceway `.glb` files were checked fresh against their scripts. The apps' files have no registered ctest check, so it has to be run by hand with `blender_add_asset_freshness_test`.
- Light assets for phones and the web (`RACEWAY_LIGHT_ASSET`, on by default there) are exported and staged: 15.0 MB instead of 39.1, 142 MiB of textures decoded to RGBA8 instead of 1251. Cars 3.78 MB, about 61k triangles each; circuit 11.26 MB, 2.49M drawn. The freshness check passes for all four Raceway files. The web page was 39.9 MB (17.7 gzipped).
- No agents or jobs are running.

## Raceway: next, in order
Done: the 8 missing D3D12 variants (no shader compiles from source now, over a lap at each quality), the build and tests on all three systems, the light cars seen in the app (banner at 2.2 s is whole), and the full-lap video (`~/Movies/Raceway-lap-2026-12-23.mp4`, 1440p, Ultra).

1. **Whole lap in a window at High and Ultra on studio**: both runs stalled behind another app's window. It needs an unlocked screen and a quiet machine.
2. **Never tried:** keys and mouse by hand, the web page in a browser, iOS and Android.
3. Optional: the first frame on Windows still takes 3 to 4.4 s, about 2.5 s of it before the first shader loads, probably model import and upload. Not timed in detail.
4. CI on the pull request, then review and merge.

## Raceway: open decisions and known faults
- Fixed: the old `BlendImport` test crash on a loaded Windows box (`Tests/BlenderTests.cpp`). A slowed stand-in Blender on linux now fails cleanly; 5 normal runs on win passed, but the slowed case was not repeated there.
- CLAUDE.md's reference detail moved to `docs/claude/`.
- Weak spots in the picture: the start of the hairpin shot is grey until about 2.5 s; the bumper shot is mostly sky and tarmac; thin pole shadows cut gaps in the smoke; smoke casts no shadow; people look like mannequins nearer than about 12 m and do not move; grass bits and marbles are barely visible; no heat haze.
- Speckled shadow edge on car 8 at 38.5 s, in the full and light versions; cause not looked into.
- The first frame of a `--sequence` has no motion blur, so a looped video shows a small jump there.
- About 1 still in 5 to 8 at the same `--at` differs by at most 1/255; it did before the smoke work too.
- GCC 16 gives one `-Wstringop-overflow` in `Tests/TextureTests.cpp`, unrelated to this work.
- Vulkan validation was never run: linux lacks `vulkan-validation-layers`.

## Raceway: what was built
- **Race** (`Race`, `RaceTrack`): a pure function of time over a 42.19 s lap of 1729.5 m, seamless. 12 cars in groups 0-4, 5-8, 9-11. Car 1 locks up at 1.9 s and passes into the hairpin at 4.3 s; car 0 passes back at 38.7 s. The cars follow `racingLine` from the layout, where the rubber is painted. Shown wheel spin is limited to 0.42 rad a frame, because true spin broke the motion blur.
- **Cameras** (`RaceCameras`), start in seconds: into hairpin 0.9, crane 5.4, chase 9.6, helicopter 13.4, kerb 17.6, wheel arch 20.6, esses 24.2, bumper 27.9, back straight 31.6, banked corner 35.3, side by side 37.6, finish line 41.1 (through the lap end to 0.9). Times are fixed numbers: a new track or car size means checking them again.
- **Effects:** `RaceEffects` (smoke, sparks, dust, exhaust pops), `RaceMarks` (skid marks for the whole lap, built at start), `RaceLights` (headlights and brake glow for the nearest 4 cars, without shadows).
- **Look** (`RaceLook`): Performance (no ray tracing), High, Ultra. Weak devices use the library's pixel budget and the `Mobile` trace profile.
- **Assets:** `RacewayCars.py` (design A, shared parts) with `RacewayCarB.py` and `RacewayCarC.py`: 12 cars, about 117-119k triangles each, limit 120k, 12.4 MB. `RacewayCircuit.py` with `RacewayStadium.py`: 26.7 MB, about 9.06M triangles drawn, almost 14,000 figures. Any edit to a script makes its `.glb` stale, and the light files run the full scripts, so they go stale too.
- **Asset contract:** the app finds cars by the nodes `Car_NN`, `Body_NN`, `Wheel{FL,FR,RL,RR}_NN` and `Hub.._NN`, the `racewayCar` extras, and the per-car materials `BrakeLamp_NN`, `BrakeDisc_NN`, `HeadLamp_NN`. The track is the `racewayLayout` extras on node `Track`; the road matches it within 1 cm. Cars face glTF +Z, origin on the ground midway between the axles.

## Raceway: library features added
- `appendModel` (`Scene/ModelMerging.h`): two files drawn as one model, as `Renderer::render` takes a single `GpuModel`.
- Particles: `suppliedBirths` with `ParticleEmitter::bear`, `bounce`, `raggedness`, `stretchSeconds`, `shadowing`.
- `Blocks::SurfaceMarks` and `RenderOptions::surfaceMarks`.
- Per-instance levels of detail: `makeCoarserIndices`, `UploadSettings::coarserDetailShares`, `RenderOptions::detailPixelError`, `ShadowSettings::detailTexelError`.
- Motion blur's tile search in two passes (`MotionBlurRowProgram`); `RayTracingTier::visibilityRaysAfterCut`, which cured grey mottling on the first frame after a cut.
- Bench: `--bench-offscreen`, `renderBench`, `runBenchedApp` and `runBenchedAppIfReady`.
- Fixed on the way: a model replaced in place with ray tracing on read out of bounds; materials changed every frame made the CPU wait for the GPU.
- New options are off by default. A review by reading found the other demos unchanged; Vault and SunkenTemple stills were bit-identical across the last tracing change.

## Raceway: tests and speed so far
- Tests: 338 + 257 + 307 on studio, linux and win (`EACPModelsTests`, `EACPModelsBlocksTests`, `EACPModelsRenderTests`).
- studio, full screen 1920x1080 at 60 Hz, High, each shot alone: median 16.7 ms in all 12, GPU 7-11 ms, occasional missed frames; the chase shot at 9.6 s is weakest (average 17.1, p95 22.4). Whole lap at Performance: median 16.67, p95 17.8.
- studio, 2560x1440 High, off-screen: CPU 5-12 ms, GPU 9-12.5 per shot.
- win, 1280x720 off-screen, whole lap, frame interval p50/p95: Performance 13.7/20.7, High 18.0/24.5, Ultra 18.2/24.8; GPU p50 3.2, 5.3, 5.7. First frame 2.9, 4.4, 3.7 s (6.2, 7.4, 7.3 before the variants).
- Commands: `Raceway --bench-offscreen --frames N`; `--still out.png --at S --size WxH --quality High`; `--sequence DIR --fps --from --to`.

## Raceway: working on it
- eacp on the boxes is develop 40475a94. On studio pass `-DCPM_eacp_SOURCE=$HOME/.cache/CPM/eacp/c8c3cffed71b9ced64637d0ce16aafb783b65c65` (a cache folder name, not a commit), as CPM's default pick there is stale.
- Export assets only on `win` (Blender 5.3.1). Everywhere else configure with `-DEACP_MODELS_EXPORT_ASSETS=OFF`: linux has Blender 5.3.0, and studio's hangs over ssh. A full car export took 15-30 minutes on the busy box. Provenance must name the encoder as `basisu 2.50.0`; the helper scripts `cars_export.sh` and `stadium_export.sh` write only `basisu`, which fails the freshness check.
- Build folders kept for the next step: `studio:~/Code/tmp-raceway-app`, `linux:~/Code/tmp-raceway-linux`, `win:C:/Code/tmp-raceway-win`. Remove them when the demo is finished.
- To sync a consistent tree to a box: `git archive $(git write-tree)`, which takes what is staged.

---

# Flagship demo plan: "The Vault", a night-time collector's gallery

## Current state (2026-12-18)
- Branch `vault` is pushed to origin (tracking `origin/vault`) and holds steps 1-9, the Basis texture switch, the test-speed work, the parallax/light-shaft/soap-film commit, the deeper height maps (21ee91f) and the soap film's light box (61f3d7e). Nothing is staged. Every commit's tree passed the full ctest on studio (Metal), linux (Vulkan) and win (D3D12 via win-desktop), plus the web Debug build on studio.
- Step 9 is committed (65d0e12, d2f690b): the blocks' `Tracer` runs on eacp's ray queries (hardware, or eacp's compute fallback), with a `prepare(Frame&)` hook recorded before the tracing pass; masks above 0xff are refused. It matched the old compute tracer ray for ray on every path before that tracer was removed; the device tests now compare against a CPU brute-force reference in the tests. 129/129 on studio, linux and win, the web trace suite and `VaultHeadless`, against eacp cf221845.
- Done: textures (KTX2, BC, anisotropy, texture arrays); G-buffer, TAA, auto-exposure, grading; layered materials; LTC rect lights and soft spot shadows; trace interface with denoiser; ray-traced reflections, shadows and AO, light shafts, depth of field; `Vault.py` and `Assets/Vault.glb`; the Vault app with `--check` and per-exhibit goldens.
- Vault textures are Basis Universal (ETC1S albedo, UASTC normals and data maps), encoded by a pinned basisu 2.50 built on studio. `Vault.glb` is 7.8 MB; the Release web page is 20.6 MB.
- eacp PR 529 (ray queries) is merged into develop, so this repo builds against develop with no `CPM_eacp_SOURCE` override.
- Old workspace for the eacp change, now only for reference: `~/Code/EACPRayQueries` (eacp checkout on `ray-queries`). Its EACPModels checkout is a stale pre-rebase `vault` (4 commits not in the real branch; don't use it, or reset it only after checking those commits are obsolete), and its CMakeLists needs `-DEACP_MODELS_ENABLE_TESTS=ON -DEACP_MODELS_ENABLE_EXAMPLES=ON` for this repo's tests to run. Agents so far built this repo from `~/Code/eacpblendersupport` with `-DCPM_eacp_SOURCE=<a temporary eacp clone on the box>` instead.

## eacp PR 529: ray queries
- https://github.com/eyalamirmusic/eacp/pull/529 is **merged into eacp's develop** (2026-12-18, merge commit 3968fbee). Final head 478c7995, CI 12/12 green. The `ray-queries` branch and the `~/Code/EACPRayQueries` workspace are no longer needed for it.
- Commits:
  - 18caa3cd: ray queries with acceleration structures (Metal intersection queries, D3D12 RayQuery at SM 6.5, Vulkan `VK_KHR_ray_query`).
  - cf221845: the compute fallback (GPU-built LBVH, stackless walk within WebGPU's limits), chosen where hardware ray queries are missing, forceable with `setRayQueryFallback` / `EACP_RAY_QUERY_FALLBACK=1`.
  - c4779f52: the macOS test no longer asserts ray tracing on a paravirtual (VM) GPU; D3D12 never builds an empty top level (a mask-0 placeholder instance); a D3D12 quirk `rayQueriesIgnoreTMin` sends WARP to the fallback, because WARP's hardware ray queries sometimes report hits nearer than tMin (`EACP_D3D12_WARP_RAY_QUERIES=1` overrides, `EACP_D3D12_QUIRKS=1` forces); new test `aSceneRebuiltEmptyMissesEveryRay`.
  - 4c649517: GCC 15/16 `maybe-uninitialized` fix (`ComputeTopLevel::instanceInputs` is a plain `Buffer`); WARP matched by the software flag, Basic Render IDs (0x1414/0x8c) or `EnumWarpAdapter`'s LUID; the D3D12 adapter is logged once at device creation.
  - fe154270: Vulkan quirk `accelerationBuildsAssumeWideSubgroups`: lavapipe with subgroups under 8 takes the fallback (`EACP_VK_LAVAPIPE_RAY_QUERIES=1` overrides, `EACP_VK_QUIRKS=1` forces); test `lavapipeOnNarrowSubgroupsTakesTheFallback`.
- Code-review fixes (029714b2..478c7995):
  - The triangle buffers a bottom level reads must outlive it (header doc).
  - The fallback caps both levels at 65535*32 leaves (`maxComputeLeaves`), so no build dispatch exceeds 65535 groups; oversized levels are refused with a log.
  - D3D12 marks a structure built only when its build was recorded.
  - D3D12 takes the fallback when it can't build hardware ray queries (no DXC loaded and no embedded DXIL); the choice is per device, so scenes and programs stay on one path. New `Device::isRayQueryFallbackForced()`. Enable DXC before making scenes or programs.
  - An unusable scene (unassigned, unbuilt, other path) binds a shared per-device empty scene on every backend and path, so every ray misses. A program's first prepare records one small build for it.
  - `RayQueryPathTests` excuses anyHit/acceptFirstHit mismatches only where the CPU reference finds the ray grazing and inside no triangle; it now catches the WARP tMin ray.
- Verified:
  - Metal hardware (studio, M4 Max) and D3D12 hardware (win, RTX 5070 Ti, driver 610.88) match the CPU reference and the fallback ray for ray.
  - The fallback passes everywhere: Metal, D3D12, WARP, Vulkan (Honeykrisp and lavapipe) and the web.
  - Vulkan hardware ray queries on lavapipe: on linux (aarch64, Mesa 26.2.6, `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.aarch64.json`, `LP_NATIVE_VECTOR_WIDTH=256`), 6000/6000 against the reference and the fallback, built and refitted, with zero Khronos validation messages (the layer is unpacked at `~/vvl` on linux). CI's "Linux Clang Vulkan" runs x86 lavapipe (256-bit) with hardware ray queries on, so CI covers this path too.
  - This repo's full suite against cf221845. Against the review fixes it builds on studio, but its test run didn't finish (studio went unreachable); not yet rerun.
  - The review fixes: studio GPUTests 903/903 and GPUCodegenTests 412/412 (also forced fallback); win RTX GPUTests 932/932 without DXC; WARP passes every RayQuery group. Linux was unreachable, so only CI covered it.
- Pre-existing, unrelated: with `EACP_D3D12_DXC=1`, three `Intrinsics` hyperbolic tests fail on D3D12 (same before the PR's fixes).
- Known driver bugs, handled by quirks:
  - WARP's tMin bug. Not reported upstream.
  - Lavapipe on aarch64 crashes in its own BVH build, because `lvp_radix_sort_config` hard-codes 8-wide subgroups while 128-bit NEON gives 4. Seen on Mesa 25.2.8, 26.2.6 and 26.2.7. A raw-Vulkan repro for a Mesa report is at `~/Code/EACPRayQueries/lvp-repro/repro.c` (not in git). Not reported yet; whether to file it is the user's call.
- Not verified: Vulkan ray queries on a discrete GPU (NVIDIA/AMD/Intel). This is nice to have, not a merge blocker. It may be possible on win's RTX if eacp's Vulkan backend builds on Windows.

## Next
1. **Run this repo's full suite against eacp develop** (with PR 529 merged, no `CPM_eacp_SOURCE` override) on linux and win (the demos' checks are gone; only library tests remain). Studio is done (2026-12-18, eacp develop 61924582): non-unity Debug 129/129; with CI's settings (`-DEACP_CI_BUILD=ON`, unity on, warnings as errors) native 129/129 and web 153/153 including the trace suites. The unity build first failed on anonymous-namespace clashes that predate step 9 (`pi` in `SheenBrdf.cpp`; `luminanceOf`, `smoothClamped`, `hasSize`, `levelFormat` in the blocks) and on missing `.targetOffset` initializers in `VaultExhibits.cpp` on the web; fixed and staged with step 9 (shared helpers in `Program/ShaderHelpers.h` and `Textures/TargetSizes.h`). Build linux and win with `-DEACP_CI_BUILD=ON` too, since CI does. Win is done (2026-12-18, `vault` d2f690b): non-unity Debug 129/129 (eacp develop 13d97b88) and CI settings 129/129 (eacp develop b8693338), both on win-desktop. Linux is done (2026-12-18, `vault` c28c1ff, eacp develop cc8706fc): non-unity Debug 129/129 and CI settings 129/129, `Vault.check` passing in both. Step 1 is complete on all three boxes.
2. Done: step 9 is committed on `vault` (65d0e12 unity-build fixes, d2f690b the tracer on ray queries).
3. Done: studio's PR-testing leftovers and the `~/Code/EACPRayQueries` workspace are removed (2026-12-18), including the lavapipe repro; no Mesa report is planned.
4. Optional check on CI: the Windows jobs pass without printing the new D3D12 adapter line (it only appears in failing tests' output), so it's unconfirmed which of the three WARP checks fired there.
5. Later: recheck the NVIDIA D3D12 empty-dispatch workaround on a newer driver (win has 610.88; 617.42 is the safer target, as 621.47 has reported ray-tracing crashes). Add a Mesa version gate to the lavapipe quirk once Mesa fixes it.
6. Optional: alpha-tested traces (Mask materials as non-opaque runs with a candidate test), replacing the CPU handling in the renderer's `TracedScene`.
7. Vault look. Committed (b7783f7, 2026-12-18, 137/137 on studio, linux, win): light shafts march every spot (up to six, `maxLightShaftSpots`), Vault haze retuned (density 0.1, intensity 2, anisotropy 0.6, 32/20 steps); the soap film has film IOR 1.5, thickness 100-800 nm with a drained/swirled thickness texture, roughness 0.25. Soap film fixed (committed, 61f3d7e, 2026-12-18; 140/140 on studio, linux, win): a ceiling-hung light box `SoapLamp` (a second `eacpRectLight`, 0.6 x 0.45 m, 12 nits) faces the film, which is tilted back on a shorter stem to mirror it, roughness 0.05; the headless check expects two rect lights; VaultBeetle and VaultBrushedSteel goldens updated on all three backends. The bands now show clearly. Earlier, committed (37da4cf): the white specks on the plinths and the lantern's brass were lone traced-reflection rays kept by the denoiser's history; the denoiser now dims a sample brighter than all its neighbours (reflections only), with goldens updated on all three backends.
12. Test speed (committed, 6b8208a): the rule is no test over 5 s, aiming for 1-2 s. Full suite: studio 106 s to 53 s, linux 183 s to 67 s, all 130 passing on all three boxes; no single case over 2 s on studio or linux. Left: `BlenderExport.exportWithBlender` about 2.4-3 s (three Blender launches; a fake exporter for its rebuild steps would fix it); `VaultGolden` is split into six ctest entries (`VaultGolden.<exhibit>`, dotted so `GROUP_BY PREFIX` splits them; b7783f7), each under 1.6 s; win once showed 20-26 s first runs of `ExtensionGolden` cases that a repeat on the same build couldn't reproduce (1.3 s), probably the driver compiling new shaders once.
8. Height maps: parallax occlusion mapping, committed (b7783f7, 2026-12-18, 137/137 on all three boxes, web Debug builds). `Material::height` from `EACP_materials_height`; `MaterialMap::height`; `hasParallax` in the PBR and G-buffer shaders; the march in the blocks' `Shading/Parallax` (8-24 layers by view angle plus refinement, UV-per-metre from screen derivatives). Then committed (21ee91f, 2026-12-18, 140/140 on studio, linux, win): `RenderOptions::parallax` (default on; off picks the existing non-parallax variants); `VaultParallax.{marbleFloor,plasterWall,stonePlinth}` render grazing views on/off/difference to `<build>/Tests/GoldenOutput/<backend>/VaultParallax/` and check they differ; depths now marble 6 mm, plaster 12 mm, stone 10 mm, with `Recipe.relief` keeping the normal maps at the old strength; Vault.glb re-exported; VaultBeetle/BrushedSteel/Velvet goldens updated on all three backends. Then committed with item 13 (94658de): the three grazing cameras moved closer onto lit surfaces (wall exposure x8, plinth x3), and each test now requires a share of pixels to change by more than 8/255 (floor 0.025, wall 0.015, plinth 0.08; measured about 0.052, 0.031 and 0.162 on studio, linux and win alike). Studio 140/140; linux and win ran the parallax tests and `Vault.check`, 4/4 each. Floor and plinth relief shows clearly. The wall is still faint because the plaster height map is smooth, so only a stronger plaster height map in `Vault.py` would help.
9. Phones: an eacp change for ASTC and ETC2/EAC texture formats and support queries, so Basis transcodes there instead of decoding to RGBA8.
10. Smaller gaps: reflection hits use material factors only and get no shadows; skinned and morphed meshes trace in rest pose; morph-only motion is missing from motion vectors; rect lights cast no map shadows; the web trace tests need node 25 or newer (with JSPI; point `EACP_WEB_TEST_NODE` at node@26 on studio).
11. Done: the agent worktrees under `.claude/worktrees/` are gone.
13. Committed (94658de, 2026-12-18; 140/140 on studio and linux, win 139 + 1 skipped): the camera loop is 2x faster (72 s to 36 s, focus pull 6/s; the turntables spin 2x too). The velvet cushion is replaced by a 153-facet 8-fold triple-brilliant diamond, radius 0.18, on a black lacquer pedestal, spot 220 cd; there is no sheen exhibit any more (VaultVelvet goldens deleted). The renderer draws transmissive surfaces back to front in up to 3 screen-overlap layers (`Blocks::overlapLayers`), rebuilding the scene-colour pyramid per layer, so the restored vitrine glass shows the diamond (test `Transmission/glassSeesGlassBehindIt`). The diamond still reads a bit grey, and the glass is subtle from the front.
14. PR https://github.com/eyalamirmusic/EACPModels/pull/16 (vault into main) is open with CI fully green (6224bcc, 2026-12-19). CI fixes on the way: unity-build name clashes (shared `VectorPacking.h`/`BindingPacking.h`, c2475da); `SinglePage.mjs` inlines eacp's new `eacp-app.js` (eacp b1e3fbc292 moved the host script out of `app.html`; this also broke main's Web pages job); trace samplers keep sin/cos angles in [-pi, pi], with TraceDevice tolerances from WGSL's sin/cos bound (SwiftShader); VaultParallax renders one frame without traced effects (WARP); Linux non-Vulkan lanes skip `Vault.check`; Windows CI lanes keep crash dumps and print stacks. Windows ARM64 WARP: its pixel-shader JIT crashes once a shader passes about 27 buffer loads plus texture samples (fewer with per-sample shading), so `Blocks::isWarpOnArm64` skips the large-shader GPU tests and the Vault/ClockworkWorkshop checks there (exit 77). Notes: /tmp/warp-arm64-results.md (not in git). Remove the skip once Microsoft fixes WARP. Later: precompile the parallax-off PBR variants so VaultParallax runs in under 60 s on CI's WARP.

## What the demo shows
- A 36 s cinematic loop through a small museum vault at night, plus a free-orbit mode, `--check`, and a web page like the other demos.
- A polished marble floor and a glass vitrine show ray-traced reflections and refraction.
- Each exhibit shows off one material:
  - a car-paint sculpture: metallic flakes under clearcoat
  - a velvet cushion: sheen
  - a brushed-steel watch: anisotropy
  - a beetle and soap film: iridescence
  - a cut diamond: dispersion
  - a jade lamp: diffuse transmission
- Every surface uses authored, high-resolution texture sets: albedo, normal, ORM and height, all block-compressed.
- Lighting: a rectangular area light, spotlights with soft ray-traced shadows, ray-traced ambient occlusion, an emissive neon sign, and a real `.hdr` environment.
- Post-processing: temporal antialiasing, depth of field, auto-exposure, colour grading and volumetric light shafts.

## Ray-tracing design: eacp owns tracing, we own what comes after
- eacp's ray queries are portable on their own: hardware ray queries where the device supports them, and a compute BVH fallback everywhere else (the web, older GPUs, drivers without ray queries). The same shader runs on every device; eacp picks the path, and a switch can force the fallback for testing.
- One "trace" interface lives in the blocks library. It takes rays and writes hits (distance, normal, triangle, instance, barycentrics). It sits on eacp's ray queries.
- Step 5's compute ray tracer was the prototype. Its traversal moves into eacp as the fallback; the fallback's BVH is built on the GPU, so acceleration structures are still built from GPU buffers. This repo's own compute back end was removed in step 9, after matching eacp's ray queries ray for ray.
- This repo picks only the quality tier: the web and fallback devices get fewer, lower-resolution rays.
- Everything after the trace step is shared and lives here: shading at hit points, denoising, TAA, blending with environment lighting.

## Work in this repo, in order
1. Texture pipeline: KTX2/BC loading, anisotropic sampling, texture arrays to get past the 16-slot ceiling.
2. Thin G-buffer prepass (depth, normals, roughness, motion vectors), then TAA, auto-exposure and colour grading.
3. The new materials: sheen, anisotropy, iridescence, dispersion, diffuse transmission, multiscatter GGX, a flake layer.
4. Rectangular area lights (LTC) and soft shadows.
5. The trace interface and the compute back end: BVH build and refit, traversal kernels within WebGPU's default limits, a denoiser, compositing.
6. Ray-traced reflections, shadows and AO on top of it; volumetric light shafts and depth of field.
7. Asset: a procedural `Vault.py` Blender generator with baked or procedural texture sets.
8. The demo app, a headless check, and golden images per material.
9. After step 5 works: the eacp ray-query change (with its fallback), then the trace interface moved onto eacp's ray queries, tested to match step 5's compute tracer before that tracer is removed.

## Work in eacp, as its own change through a workspace
- A device flag for hardware ray-query support; false on WebGPU and on unsupported devices, which then use the fallback.
- Acceleration structures:
  - bottom level from existing vertex and index buffers;
  - top level from instances (transform, ID, mask);
  - build, rebuild and refit recorded in a frame, with eacp handling scratch memory and barriers.
- Binding them on compute and render passes. On Metal this includes marking every referenced bottom-level structure as resident.
- An inline ray query in the shader language: a closest-hit result, a candidate loop for alpha testing, and an "any hit" flag for shadow rays.
- Emitters:
  - Metal intersection query;
  - HLSL RayQuery built with DXC at Shader Model 6.5;
  - GLSL ray-query extension compiled to SPIR-V 1.4;
  - on the web, and wherever the device lacks support, the fallback below.
- A compute fallback: a BVH built and refitted on the GPU from the same buffers, bound behind the same acceleration-structure slot as a few storage buffers, and `traceRay`/`traceAnyHit` lowered to a stack-based walk within WebGPU's default limits. Chosen automatically, and forceable so tests compare it with hardware ray for ray.
- Precompiled-shader targets for DXIL and the newer SPIR-V (and the fallback's variants), and the Vulkan device enabling the ray-tracing extensions when present.
- GPU tests reading hits back on every backend, through both paths where hardware exists; a small ray-traced-shadows sample that runs everywhere, including the web; and a README section.
- Deliberately not in eacp: denoising, shading, quality tiers.
- Optional, separate eacp change: bindless textures, which would replace the texture-array workaround at hit points.

## Decisions
- Textures: all generated in Blender. `Vault.py` builds procedural materials and bakes them to texture sets, so everything is reproducible from source and no scanned assets are committed.
- eacp ray queries: start once the compute back end works, so the trace interface is proven before eacp's API is shaped around it.
- The ray-query fallback lives in eacp, not here: without it `traceRay` would not be portable, and every eacp user would have to write their own.
- Web: a reduced tier, chosen automatically. Same scene and materials, but quarter-resolution rays, one bounce and lighter effects.
- Delivery: one long-lived branch holding all the work, merged once the demo is done. The eacp change stays its own branch in a workspace.
