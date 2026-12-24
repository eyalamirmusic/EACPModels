# Apps, bundled assets and Blender export

## Adding an app

- An app is `eacp_add_app(<App> <sources>... BUNDLE_ID ... DISPLAY_NAME ...)`,
  then `eacp_set_gui_subsystem` and `set_default_target_setting` (eacp's
  `CMake/TargetSetup.cmake`).
- Its `main()` returns `Graphics::runWindowedApp<View>()` or
  `Apps::run<App>()`.
- A new demo joins the `apps` list in `Apps/CMakeLists.txt`, which on the web
  also writes it as one self-contained page (`eacp_models_web_single_page`,
  `CMake/WebPages.cmake`) that CI publishes to GitHub Pages.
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
