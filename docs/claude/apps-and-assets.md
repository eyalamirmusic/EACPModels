# Apps, bundled assets and Blender export

## Adding an app

- An app is `eacp_add_app(<App> <sources>... BUNDLE_ID ... DISPLAY_NAME ...)`,
  then `eacp_set_gui_subsystem` and `set_default_target_setting` (eacp's
  `CMake/TargetSetup.cmake`).
- Its `main()` returns `Graphics::runWindowedApp<View>()` or
  `Apps::run<App>()`.
- A new demo joins the `apps` list in `Apps/CMakeLists.txt`, which on the web
  also writes it as one self-contained page (`eacp_models_web_single_page`,
  `CMake/WebPages.cmake`) that CI publishes to GitHub Pages. Give it a card in
  `Assets/web/gallery.json` (place, one line of text, alt text) and a still
  (below): without them it comes last in the gallery, under its `DESCRIPTION`
  and a placeholder.
- Apps stay thin: what a demo works out that another app could use goes in the
  libraries.

## Mobile and web

- `EACPModels::Render::TouchNavigable<View>` (`Input/TouchNavigation.h` in
  `Lib/EACPModelsRender`) turns fingers into the mouse gestures the views
  already answer.
- `EACPModels::bundledAssetFile` (`Files/BundledAssets.h` in `Lib/EACPModels`)
  reads back a model an app carries on iOS, Android and the web, where an app
  has no path to a file. `bundledAssetBytes` and `importBundledGltf` read it
  in place, writing no file.
- `eacp_models_bundle_assets` (`CMake/BundleAssets.cmake`, defined once the
  library is added, so downstream projects have it too) embeds the model
  through eacp's ResEmbed.

## Regenerating the page stills

`Assets/web/stills/<demo>.jpg` (1280 x 720, at most 150 KB) shows each demo on
the GitHub Pages index. `python3 Tools/web/render_page_stills.py <build>`
renders them all from a Release build of the apps, or only the demos named
after the build directory. It needs `ffmpeg`. Each demo's moment and camera are
in the script's `DEMOS`: add an entry with a new demo, and rerun it when a
demo's look changes. `AnimatedCharacter` and `Viewer` are drawn with the model
the web build bundles, not with a downloaded sample.

## Blender export

- `blender_export_assets` (`CMake/BlenderExport.cmake`, its build and test
  steps in `CMake/BlenderExport/`) exports `.blend` and generator sources at
  build time where Blender is found and uses the committed `.glb` otherwise.
- `ENCODERS basisu`, as the Vault's KTX2 textures need, also wants Basis
  Universal's `basisu` at the release `CMake/Basisu.cmake` pins, built once
  per machine by `cmake -P Tools/basisu/BuildBasisu.cmake`, and records its
  version in the provenance.
- `blender_add_export_freshness_tests(<target>)`, called where tests are
  defined, registers the committed files' freshness tests.
- The provenance `blender_export_assets` records is read by
  `readAssetProvenance` (`Files/AssetProvenance.h` in `Lib/EACPModels`). Keep
  the two sides' hashing in step.

## The temple's two files

`Assets/src/SunkenTempleLight.py` runs `SunkenTemple.py` and
`SunkenTemplePlants.py`, so a change to either makes both temple `.glb` files
stale: export and stage both. `ConservatoryLight.py` runs `Conservatory.py` the
same way, and replaces a few of its lines by their text, so its export fails
when one of those has changed.

## The human's files

- `Human.glb` and `HumanLight.glb` both come from `HumanBase.py` and the
  `Human*.py` scripts it imports (not `HumanMoves.py`), with `full` or `light` as
  its last argument: a change to any of them makes both files stale. Export and
  stage both.
- The build never exports them, because the scripts need source files that have to
  be downloaded by hand. `docs/human.md`, "Making a person", has the commands.
- Apps/Human embeds the light file on iOS, Android and the web, or with
  `-DHUMAN_LIGHT_ASSET=ON`. Joints, face shapes and materials are found by name:
  `OwnAssets/humanLightStandsInForTheFull` checks that the light file keeps them.

## Overclock's files

- `OverclockStreetLight.py`, `OverclockVesperLight.py` and
  `OverclockWardenLight.py` run the full scripts for the web and phones, so a
  change to a full script makes both of its `.glb` files stale. The first two
  replace a few lines by their text, as `ConservatoryLight.py` does. The app
  finds nodes, bones and morphs by name: a light file keeps them all.
- `OverclockStreet.py` uses `RacewayCircuit.py` and `RacewayStadium.py`, so a
  change to either also makes `OverclockStreet.glb` stale; `OverclockBaton.py`
  uses `OverclockWarden.py` the same way.
- `OverclockVesperBody.glb` and `OverclockWardenBody.glb` in `Assets/src` are
  sources, not exports: nothing here rebuilds them (`Assets/LICENSE.md`).
- Blender packs the Warden's texture atlas differently on every run, so each
  export of `OverclockWarden.glb` differs in bytes and UVs, not in geometry.
