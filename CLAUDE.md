# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with
code in this repository.

## Git Rules

Claude must never commit or push without explicit permission from the user in
the current conversation, and must never appear in commit metadata: not as
author or committer, and not as a `Co-Authored-By` trailer or a "Generated
with Claude" line in the message.

## Project Overview

EACPModels loads 3D models (glTF 2.0, `.gltf` and `.glb`, for example
exported from Blender) and renders them with
[eacp](https://github.com/eyalamirmusic/eacp), plus demo apps that show them. It is a downstream eacp project: eacp is a
dependency fetched through CPM, never vendored or edited here.

- `Lib/EACPModels` — the `eacp-models` static library, namespace
  `EACPModels`, included as `<EACPModels/EACPModels.h>`.
- `Lib/EACPModelsBlocks` — the `eacp-models-blocks` static library,
  namespace `EACPModels::Blocks`: pieces a game builds its own renderer
  from (`Program`, `Mesh`, `Culling`, `Instances`, `Shadows`, `Shading`,
  `Sky`, `Quality`, `Bloom`, `GBuffer`, `Temporal`, `Exposure`, `Grading`,
  `Trace`, `Volumetrics`, `Focus`, `Blur`, `Particles`, `Water`, `Lens`,
  `Shelter`, `Effects`, `Wind`).
  `Apps/BlocksScene` assembles them as a game would.
- `Lib/EACPModelsRender` — the `eacp-models-render` PBR renderer, namespace
  `EACPModels::Render`, included as `<EACPModelsRender/EACPModelsRender.h>`.
- `Apps/Viewer` — the `Viewer` demo: a `GPU::GPUView` in a window.
- `Apps/Conservatory` — the flagship demo (`Assets/src/Conservatory.py`):
  traced GI, particles, water, lens finish; the README's entry has the rest.
- `Tests` — the `EACPModelsTests` NanoTest suite (the framework eacp's own
  tests use).
- `CMake/` — `CPM.cmake` (fetches CPM 0.40.2, eacp's version),
  `Findeacp.cmake` (eacp's `develop` branch), `FindNanoTest.cmake`.

## Build Commands

Builds and tests run on the remote build machines, not this MacBook: `studio`
(macOS), `linux` (Fedora aarch64) and `win` (Windows/MSVC; tests that open a
window through `win-desktop`). Push or copy the tree there and build in that
box's own build directory.

```bash
# Configure (fetches eacp develop from GitHub)
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF

# Build all targets, or one
cmake --build build
cmake --build build --target Viewer

# Tests
ctest --test-dir build --output-on-failure
./build/Tests/EACPModelsTests

# The demo
open build/Apps/Viewer/Viewer.app          # macOS
./build/Apps/Viewer/Viewer                 # Linux
build\Apps\Viewer\Viewer.exe               # Windows
```

iOS and Android build on `studio` (Xcode, and the Android SDK with NDK
30.0.16248370 in `~/Library/Android/sdk`; Gradle needs
`JAVA_HOME=/opt/homebrew/opt/openjdk`). The README's "iOS" and "Android"
sections have the configure lines, the simulator test run and the
`Run<suite>OnAndroid` targets.

Keep `EACP_UNITY_BUILD` off and pass it explicitly, as eacp's own CLAUDE.md
says, so `compile_commands.json` keeps one entry per file.

## Changing eacp

eacp is read-only from this repo. When a change here needs a change in eacp,
stage a workspace (the `workspace` skill) holding this repo and an eacp
checkout as flat siblings, and configure from the workspace root, whose
CMakeLists passes `-DCPM_eacp_SOURCE=<path to the eacp checkout>`. A one-off
local build can pass the same flag directly:

```bash
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Debug -DEACP_UNITY_BUILD=OFF \
      -DCPM_eacp_SOURCE=$HOME/Code/eacp
```

Use `$HOME`, not `~`: CMake does not expand `~`. The CPM package name is
`eacp`, lowercase, the same name every eacp consumer uses so that dependencies
which fetch eacp themselves share one copy.

## Architecture

- The library links `eacp-core`; the demos link `eacp-gpu`. `Apps` is added
  only where eacp reports `EACP_HAS_GPU` (eacp publishes its capability
  variables to the cache once it is added), so gate on those variables, never
  on a platform test of our own. `eacp-models-render` is built only
  when `EACP_MODELS_BUILD_RENDER` is on (the default), so anything that
  links it (the four PBR demos, `EACPModelsRenderTests`, the web
  golden page) is gated on `if (TARGET eacp-models-render)`.
- `eacp-models-blocks` links only `eacp-models` and `eacp-gpu`, never
  `eacp-models-render`, and is built only `if (EACP_HAS_GPU)`. Its
  shaders are precompiled (`eacp_add_precompiled_shaders`), so new
  shader-authoring sources join that call's `SOURCES` too. Every block draws
  into a pass the caller opened. A program's only variants are the
  `blocksShadowFilter` and `blocksToneCurve` overrides; on D3D12 a game lists
  the pairings it draws with through `makeBlockVariants` in its
  `EACP_SHADER_SET`. Uniform groups visit under `blocks`-prefixed names so
  they merge into one uniform block; instances come in two streams,
  `InstanceTransform` at slot 1 and the game's own struct at slot 2.
  `CascadedShadowMap` keeps its cascades as layers of one depth 2D array
  (the layout every backend samples with a comparison), splits them with
  `EACPModels`'s `cascadeSplits` and `cascadeSliceSphere`, and its
  receiver reads the same `blocksShadowFilter` override, so it adds no
  variants; a game lists a cascaded program with the same
  `makeBlockVariants`. Every map (`ShadowMap`, `CascadedShadowMap`,
  `SpotShadowMaps`, `PointShadowMap`) is made of `ShadowTargets.h`'s target,
  caster pipeline and caster pass; the receivers' lookups
  (`sampleCascadedShadow`, `sampleSpotShadow`, `samplePointShadow`) take
  what they read as expressions and their filter as a `ShadowFilterChoice`
  (the override, or one fixed), so the uniform receivers and the PBR
  renderer share them. Receiver sources join the shader tool's `SOURCES`.
  `EACPModelsBlocksTests` (`Tests/BlocksTests.cpp`, CPU;
  `Tests/BlocksRenderTests.cpp`, GPU, skipped without a device) writes PNGs
  to `<build>/Tests/GoldenOutput/Blocks/`; where the build has
  `eacp-models-blocks-shaders` (`EACP_MODELS_BLOCKS_PRECOMPILED`) it also
  checks the blocks' programs load precompiled. Tests cover the libraries
  only; the apps are demos and are not tested.
- `eacp-models-render` links `eacp-models-blocks` and builds on it
  (the blocks are added first, and are built whether or not
  `EACP_MODELS_BUILD_RENDER` is on): its instance buffers hold
  `Blocks::InstanceTransform` at `Blocks::instanceTransformSlot` (`PbrShader`
  and `ShadowCasterShader` derive from `Blocks::ComposedProgram` and pull it
  behind their `hasInstances` override), and `TonemapShader` maps through
  `Blocks::applyToneCurve`, one `blocksToneCurve` variant per `Tonemapper`
  (`precompiledTonemapVariants`, listed for D3D12 in `Shaders/ShaderSet.cpp`).
  Its `ShadowRenderer` keeps its maps in the blocks' `CascadedShadowMap`
  (fitted to the scene by `fitDirectionalCascades`, handed over with
  `setCascades`), `SpotShadowMaps` and `PointShadowMap`, prepares
  `ShadowCasterShader` (the deforming, alpha-tested caster, the renderer's
  own) with `Blocks::makeShadowCasterPipeline`, and `PbrShader` reads its
  `ShadowRecords` buffer through the blocks' lookups with `pbrShadowFilter`
  (`Taps9`) fixed, so it adds no variants. Keep shadow maths and lookups in
  the blocks, not here. Its shader tool links the blocks too. With temporal
  antialiasing (or `RenderOptions::gBuffer`) it draws `GBufferShader` into
  the blocks' `GBufferTargets` first, with motion from the previous frame's
  transforms it keeps, then resolves through the blocks'
  `TemporalAntialiasing`; `TonemapShader` reads the blocks' `AutoExposure`
  and colour grading through uniforms, which add no variants. Keep the
  jitter, resolve, exposure and grading maths in the blocks. Its ray-traced
  lighting (`RenderOptions::rtReflections`, `rtShadows`, `rtAo`, all off by
  default) runs the blocks' `TracedLighting` over the trace geometry each
  `GpuModel` builds at upload (`Tracing/`, rest pose, placements refitted
  per frame) after the G-buffer, and `PbrShader` reads its records in the
  `hasTracedLighting` variant (listed for D3D12 in `PrecompiledVariants.h`);
  the blocks' `Tracer` runs on eacp's ray queries (hardware or eacp's
  compute fallback; prepared with no pass open before the pass that traces),
  and its kernels are precompiled with the blocks' other programs. `RenderOptions::lightShafts` and `depthOfField`
  draw the blocks' `LightShafts` (before the temporal resolve) and
  `DepthOfField` (after it). Keep the tracing, denoising, march and lens
  maths in the blocks.
- `PbrShader` is full: 7 storage buffers and all 16 texture slots. New data
  goes after the tables in its `shadingTables` buffer, as the shelter's
  heights and the caustics do.
- `ShaderProgram::prepare` builds a pipeline each time. A block told its
  pass's formats every frame keeps its programs in `PipelinePrograms`; never
  call `prepare` per frame.
- `Assets/src/SunkenTempleLight.py` runs `SunkenTemple.py` and
  `SunkenTemplePlants.py`, so a change to either makes both temple `.glb`
  files stale: export and stage both.
- New sources go in the module's `CMakeLists.txt` under `target_sources(...)`.
  Platform-specific ones carry the platform as a suffix, as in eacp:
  `Thing-Linux.cpp`, `-Windows`, `-macOS`, `-Apple` (`.mm` for Objective-C++).
- An app is `eacp_add_app(<App> <sources>... BUNDLE_ID ... DISPLAY_NAME ...)`,
  then `eacp_set_gui_subsystem` and `set_default_target_setting` (eacp's
  `CMake/TargetSetup.cmake`). Its `main()` returns
  `Graphics::runWindowedApp<View>()` or `Apps::run<App>()`. A new demo joins
  the `apps` list in `Apps/CMakeLists.txt`, which on the web also writes it
  as one self-contained page (`eacp_models_web_single_page`,
  `CMake/WebPages.cmake`) that CI publishes to GitHub Pages.
- Libraries call `set_default_target_setting` (warnings, LTO in Release) and
  `add_ide_sources`.
- Apps stay thin: what a demo works out that another app could use goes in
  the libraries. For mobile, `EACPModels::Render::TouchNavigable<View>`
  (`Input/TouchNavigation.h`) turns fingers into the mouse gestures the
  views already answer, and `EACPModels::bundledAssetFile`
  (`Files/BundledAssets.h`) reads back a model an app carries on iOS,
  Android and the web, where an app has no path to a file; `bundledAssetBytes` and
  `importBundledGltf` read it in place, writing no file. `eacp_models_bundle_assets`
  (`CMake/BundleAssets.cmake`, defined once the library is added, so
  downstream projects have it too) embeds it through eacp's ResEmbed.
  `blender_export_assets` (`CMake/BlenderExport.cmake`, its build and test
  steps in `CMake/BlenderExport/`) exports `.blend` and generator sources at
  build time where Blender is found and uses the committed `.glb` otherwise
  (`ENCODERS basisu`, as the Vault's KTX2 textures need, also wants
  Basis Universal's `basisu` at the release `CMake/Basisu.cmake` pins,
  built once per machine by `cmake -P Tools/basisu/BuildBasisu.cmake`, and
  records its version in the provenance);
  `blender_add_export_freshness_tests(<target>)`, called where tests are
  defined, registers the committed files' freshness tests. The provenance it records is read by `readAssetProvenance`
  (`Files/AssetProvenance.h`). Keep the two sides' hashing in step.
- Before writing a helper, check eacp's `Docs/Toolbox.md`: eacp probably has
  it (files, strings, maths, threads, images, JSON).
- Follow eacp's must-know rules where they apply: `Threads/Mutex.h` rather
  than `<mutex>` in public headers, `Thread` as the only thread wrapper, GPU
  rendering inside a component tree through `UI::GPUComponent`, and
  `std::function` members with a non-null default.

## Code Style

Same as eacp. Always use the most modern C++ (C++20) and RAII practices.
Use `auto` for local variables, including default construction (`auto value = Type {};`).
Signed loop counters may use `int`. Keep explicit types for data members and function
signatures.

Import common eacp types and functions into `EACPModels` in `Common.h`.
Prefer eacp and EA types wherever available, including `Vector`, `Array`, `Span`
and `OwningPointer` with `makeOwned`. Use `FilePath` and `Files` for all path and
filesystem operations.

Don't use comments unless absolutely needed. Use named functions to make code
self documenting.

Tests are NanoTest cases named `Group/whatItChecks`, registered as
`auto tName = test("Group/name") = [] { check(...); };`, with file-local names
unique within the target.

Enforced via `.clang-format` (a copy of eacp's):
- Allman brace style
- 85 column limit
- 4-space indentation (no tabs)
- Pointer alignment: left (`int* ptr`)
- Break constructor initializers before comma

Always run clang-format for edited code files.
