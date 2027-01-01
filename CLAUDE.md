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
  `Shelter`, `Effects`, `Wind`, `Marks`).
  `Apps/BlocksScene` assembles them as a game would.
- `Lib/EACPModelsRender` — the `eacp-models-render` PBR renderer, namespace
  `EACPModels::Render`, included as `<EACPModelsRender/EACPModelsRender.h>`.
- `Apps/Viewer` — the `Viewer` demo: a `GPU::GPUView` in a window.
- `Apps/Conservatory` — the flagship demo (`Assets/src/Conservatory.py`):
  traced GI, particles, water, lens finish; the README's entry has the rest.
- `Apps/Raceway` — a looping GT race seen by replay cameras (`Assets/src/Raceway*.py`).
- `Apps/Overclock` — a looping 90 s martial-arts fight (`Assets/src/Overclock*.py`).
- `Apps/Human` — a realistic person stands, looks about and walks (`Assets/src/Human*.py`).
- `Tests` — the `EACPModelsTests` NanoTest suite (the framework eacp's own
  tests use).
- `CMake/` — `CPM.cmake` (fetches CPM 0.40.2, eacp's version),
  `Findeacp.cmake` (eacp's `develop` branch), `FindNanoTest.cmake`.

## Docs index

- Read `docs/claude/blocks.md` when working on `Lib/EACPModelsBlocks`, its
  shaders, shadow maps or tests, or on a game built from the blocks.
- Read `docs/claude/pbr-renderer.md` when working on `Lib/EACPModelsRender`.
- Read `docs/claude/apps-and-assets.md` when working on `Apps`, mobile or web
  builds, bundled models, or exporting assets from Blender.
- Read `docs/human.md` when working on `HumanPerformer`, its layers or `Apps/Human`.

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

CI configures with `-DEACP_CI_BUILD=ON`, which builds the libraries, the apps
and the tests as unity builds: the sources of a target share translation
units, so a clash between two files shows up there and not in a plain build.

## Nightly tests

CI runs `ctest -LE nightly` on pushes and pull requests, and every test on its
nightly schedule and on a manual run. A ctest entry must stay under 5 s on
every CI runner and should stay under 2 s: the `Report slow tests` step lists
the ones over 2 s and 5 s in each job's summary.

- A group over 2 s on any CI runner goes in its suite's `*_nightly_groups` list
  in `Tests/CMakeLists.txt` (`*_web_nightly_groups` for the web build). List
  whole groups only.
- The iOS simulator runs the suites whole and skips only cases tagged in C++:
  a case that is slow there takes `Tags::nightly()` in its `test(...)` call.
  In a group that is not nightly, that registers the group one ctest entry
  per case.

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

## Architecture rules

- The library links `eacp-core`; the demos link `eacp-gpu`. `Apps` is added
  only where eacp reports `EACP_HAS_GPU` (eacp publishes its capability
  variables to the cache once it is added), so gate on those variables, never
  on a platform test of our own. Anything that links `eacp-models-render` is
  gated on `if (TARGET eacp-models-render)`.
- `eacp-models-blocks` links only `eacp-models` and `eacp-gpu`, never
  `eacp-models-render`. The renderer builds on the blocks: keep the shadow,
  jitter, resolve, exposure, grading, tracing, denoising, march and lens
  maths in the blocks.
- New shader-authoring sources in the blocks, receivers included, also join
  the `SOURCES` of `eacp_add_precompiled_shaders`.
- `PbrShader` is full: 7 storage buffers and all 16 texture slots. New data
  goes after the tables in its `shadingTables` buffer.
- `ShaderProgram::prepare` builds a pipeline each time: never call it per
  frame. Keep programs in `PipelinePrograms`.
- A change to `Assets/src/SunkenTemple.py` or `SunkenTemplePlants.py` makes
  both temple `.glb` files stale: export and stage both.
- `CMake/BlenderExport/AssetProvenance.cmake` and
  `Lib/EACPModels/Files/AssetProvenance.h` hash asset provenance the same
  way: keep the two sides in step.
- New sources go in the module's `CMakeLists.txt` under `target_sources(...)`.
  Platform-specific ones carry the platform as a suffix, as in eacp:
  `Thing-Linux.cpp`, `-Windows`, `-macOS`, `-Apple` (`.mm` for Objective-C++).
- Libraries call `set_default_target_setting` (warnings, LTO in Release) and
  `add_ide_sources`. Libraries and apps call `eacp_enable_unity_build`.
- Apps stay thin: what a demo works out that another app could use goes in
  the libraries. Tests cover the libraries only; the apps are not tested.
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
`auto tName = test("Group/name") = [] { check(...); };`.

File-local names (helpers, constants, types) are unique within their target,
in tests and apps alike, and a file-level `using namespace` brings in no more
than the file needs. A helper several test files share goes in its suite's
header: `Tests/TestHelpers.h` (core), `RenderTestHelpers.h` (render) or
`DeviceHelpers.h` (blocks).

Enforced via `.clang-format` (a copy of eacp's):
- Allman brace style
- 85 column limit
- 4-space indentation (no tabs)
- Pointer alignment: left (`int* ptr`)
- Break constructor initializers before comma

Always run clang-format for edited code files.
