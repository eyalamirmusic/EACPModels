set(CMAKE_FOLDER Tests)

find_package(NanoTest REQUIRED)

set(NANO_TEST_GROUP_BY PREFIX)

# Android runs the suites through adb on a device, which has none of the host's
# paths, so there they read the copies RunOnAndroid.cmake pushes to it.
if (ANDROID)
    set(android_test_root "/data/local/tmp/EACPModelsTests")
    set(test_asset_directory "${android_test_root}/Assets")
    set(test_sample_directory "${android_test_root}/Samples")
    set(test_golden_directory "${android_test_root}/Goldens")
    set(test_golden_output_directory "${android_test_root}/GoldenOutput")
else ()
    set(test_asset_directory "${PROJECT_SOURCE_DIR}/Assets")
    set(test_sample_directory "${CMAKE_CURRENT_BINARY_DIR}/Assets")
    set(test_golden_directory "${CMAKE_CURRENT_SOURCE_DIR}/Goldens")
    set(test_golden_output_directory "${CMAKE_CURRENT_BINARY_DIR}/GoldenOutput")
endif ()

# On iOS a suite is an app the simulator installs and launches, as eacp's own
# VideoTests is: xcrun simctl launch --console-pty <bundle id> prints the run.
function(eacp_models_add_ios_test_bundle target bundle_id)
    if (IOS)
        eacp_bundle_plist_template(plist)
        set_target_properties(${target} PROPERTIES
                MACOSX_BUNDLE_INFO_PLIST "${plist}"
                MACOSX_BUNDLE_BUNDLE_NAME ${target}
                MACOSX_BUNDLE_GUI_IDENTIFIER ${bundle_id}
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${bundle_id})
    endif ()
endfunction()

nano_add_executable(EACPModelsTests
        SOURCES
            AnimationTests.cpp
            AntialiasingTests.cpp
            BlenderTests.cpp
            Bounds.cpp
            BuildExportTests.cpp
            BundledAssetsTests.cpp
            CompactExportTests.cpp
            EnvironmentTests.cpp
            ExtensionTests.cpp
            GameMetadataTests.cpp
            GltfImporter.cpp
            ImageDecode.cpp
            KhronosMaterials.cpp
            LayeredMaterialTests.cpp
            LevelOfDetailTests.cpp
            LibraryHelpers.cpp
            LightsAndUvTransform.cpp
            LiveModelTests.cpp
            MaterialExtensionTests.cpp
            MeshExtractionTests.cpp
            MeshProcessingTests.cpp
            ModelFormatTests.cpp
            ObjImporterTests.cpp
            OwnAssets.cpp
            PoseEvaluationTests.cpp
            ProceduralTests.cpp
            ShadowMathsTests.cpp
            TextureTests.cpp
        TARGETS eacp-models)

target_compile_definitions(EACPModelsTests PRIVATE
        EACP_MODELS_OWN_ASSET_DIRECTORY="${test_asset_directory}")
eacp_models_add_ios_test_bundle(EACPModelsTests com.eacpmodels.tests)
eacp_models_bundle_assets(EACPModelsTests ALL_PLATFORMS
        DIRECTORY "${PROJECT_SOURCE_DIR}/Assets"
        FILES CheckerCube.glb)

# A stand-in Blender executable, so opening a .blend is tested end to end
# (subprocess, export script, temporary .glb) on boxes without Blender. Not
# where an app cannot start another program: the web, iOS and Android.
if (NOT EMSCRIPTEN AND NOT IOS AND NOT ANDROID)
    add_executable(FakeBlender FakeBlender.cpp)
    target_link_libraries(FakeBlender PRIVATE eacp-core)
    set_default_target_setting(FakeBlender)
    add_dependencies(EACPModelsTests FakeBlender)
    target_compile_definitions(EACPModelsTests PRIVATE
            BLENDER_FAKE_BLENDER="$<TARGET_FILE:FakeBlender>")
endif ()

# blender_export_assets on the generator Tests/BuildExport/Box.py: exported
# where Blender is found and otherwise the committed Box.glb, embedded for
# BuildExportTests.cpp, with its freshness test.
set(build_export_directory "${CMAKE_CURRENT_SOURCE_DIR}/BuildExport")
blender_export_assets(EACPModelsTests
        DIRECTORY "${build_export_directory}"
        SOURCES Box.py
        OUTPUT_DIR "${build_export_directory}"
        EMBED)
blender_add_export_freshness_tests(EACPModelsTests)

include("${PROJECT_SOURCE_DIR}/CMake/BlenderExport/AssetProvenance.cmake")
blender_hash_asset_source(box_source_hash "${build_export_directory}/Box.py")
target_compile_definitions(EACPModelsTests PRIVATE
        BLENDER_BOX_SOURCE_SHA256="${box_source_hash}")

if (NOT ANDROID)
    target_compile_definitions(EACPModelsTests PRIVATE
            BLENDER_BOX_SOURCE="${build_export_directory}/Box.py")
endif ()

# The freshness check against a source, options and an exporter that are not
# what Box.glb was exported with, and against a .glb that records nothing.
set(stale_directory "${CMAKE_CURRENT_BINARY_DIR}/BuildExport")
file(CONFIGURE OUTPUT "${stale_directory}/Box.py"
        CONTENT "import bpy\n" @ONLY)
file(CONFIGURE OUTPUT "${stale_directory}/export_gltf.py"
        CONTENT "# Not the exporter Box.glb was written with.\n" @ONLY)

blender_add_asset_freshness_test(NAME BlenderExport.staleSourceFails
        ASSET "${build_export_directory}/Box.glb"
        SOURCE "${stale_directory}/Box.py")
blender_add_asset_freshness_test(NAME BlenderExport.otherOptionsFail
        ASSET "${build_export_directory}/Box.glb"
        SOURCE "${build_export_directory}/Box.py"
        OPTIONS --selected-only)
blender_add_asset_freshness_test(NAME BlenderExport.otherEncodersFail
        ASSET "${build_export_directory}/Box.glb"
        SOURCE "${build_export_directory}/Box.py"
        ENCODERS basisu)
blender_add_asset_freshness_test(NAME BlenderExport.otherDependenciesFail
        ASSET "${build_export_directory}/Box.glb"
        SOURCE "${build_export_directory}/Box.py"
        DEPENDS "${stale_directory}/export_gltf.py")
blender_add_asset_freshness_test(NAME BlenderExport.otherExporterFails
        ASSET "${build_export_directory}/Box.glb"
        SOURCE "${build_export_directory}/Box.py"
        CHECK_EXPORTER
        EXPORT_SCRIPT "${stale_directory}/export_gltf.py")
blender_add_asset_freshness_test(NAME BlenderExport.noProvenanceFails
        ASSET "${PROJECT_SOURCE_DIR}/Assets/CheckerCube.glb"
        SOURCE "${build_export_directory}/Box.py")

set_tests_properties(BlenderExport.staleSourceFails PROPERTIES
        PASS_REGULAR_EXPRESSION "Box\\.glb is stale: its sourceSha256 differ")
set_tests_properties(BlenderExport.otherOptionsFail PROPERTIES
        PASS_REGULAR_EXPRESSION "Box\\.glb is stale: its options differ")
set_tests_properties(BlenderExport.otherEncodersFail PROPERTIES
        PASS_REGULAR_EXPRESSION "Box\\.glb is stale: its encoders differ")
set_tests_properties(BlenderExport.otherDependenciesFail PROPERTIES
        PASS_REGULAR_EXPRESSION "its dependenciesSha256 differ")
set_tests_properties(BlenderExport.otherExporterFails PROPERTIES
        PASS_REGULAR_EXPRESSION "its exportScriptSha256 differ")
set_tests_properties(BlenderExport.noProvenanceFails PROPERTIES
        PASS_REGULAR_EXPRESSION "CheckerCube\\.glb records no provenance")

# blender_export_assets in a project of its own: with a committed .glb and no
# Blender, with neither, and end to end with Blender where there is one.
if (NOT CMAKE_CROSSCOMPILING)
    blender_find_executable(test_blender)

    foreach (mode committedWithoutBlender missingWithoutBlender exportWithBlender)
        add_test(NAME BlenderExport.${mode}
                COMMAND "${CMAKE_COMMAND}"
                    "-DMODE=${mode}"
                    "-DROOT=${PROJECT_SOURCE_DIR}"
                    "-DFIXTURES=${build_export_directory}"
                    "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}/BuildExportProjects/${mode}"
                    "-DGENERATOR=${CMAKE_GENERATOR}"
                    "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
                    "-DBLENDER=${test_blender}"
                    "-DBLEND_SOURCE=${PROJECT_SOURCE_DIR}/Assets/src/TwoBoneRig.blend"
                    -P "${build_export_directory}/RunExportProjectTest.cmake")
    endforeach ()

    set_tests_properties(BlenderExport.exportWithBlender PROPERTIES
            SKIP_RETURN_CODE 77
            TIMEOUT 600)
endif ()

option(EACP_MODELS_FETCH_SAMPLE_ASSETS "Test pinned Khronos glTF samples" ON)
if (EACP_MODELS_FETCH_SAMPLE_ASSETS)
    include(SampleAssets)
endif ()

if (TARGET eacp-models-render)
    nano_add_executable(EACPModelsRenderTests
            SOURCES
                AnimatedRenderTests.cpp
                EnvironmentRenderTests.cpp
                GoldenImages.cpp
                GoldenRenderTests.cpp
                GoldenScenes.cpp
                InstancingRenderTests.cpp
                KhronosMaterialRenderTests.cpp
                LibraryRenderHelpers.cpp
                MaterialExtensionRenderTests.cpp
                PbrRenderTests.cpp
                RenderTests.cpp
                ShadowRenderTests.cpp
                SkinningRenderTests.cpp
                TemporalRenderTests.cpp
                TouchNavigationTests.cpp
                TraceRenderTests.cpp
                TracedRenderTests.cpp
                TransmissionRenderTests.cpp
            TARGETS eacp-models-render eacp-test-support)

    if (EACP_MODELS_FETCH_SAMPLE_ASSETS)
        target_compile_definitions(EACPModelsRenderTests PRIVATE
                EACP_MODELS_SAMPLE_DIRECTORY="${test_sample_directory}")
    endif ()

    target_compile_definitions(EACPModelsRenderTests PRIVATE
            EACP_MODELS_OWN_ASSET_DIRECTORY="${test_asset_directory}"
            EACP_MODELS_GOLDEN_DIRECTORY="${test_golden_directory}"
            EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY="${test_golden_output_directory}")
    eacp_models_add_ios_test_bundle(EACPModelsRenderTests
            com.eacpmodels.rendertests)

    # Only where the build compiles the renderer's shaders ahead of time.
    if (TARGET eacp-models-render-shaders)
        target_sources(EACPModelsRenderTests PRIVATE PrecompiledShaderTests.cpp)
    endif ()

    # The Vault demo's exhibits close up, from its own camera poses and look.
    if (TARGET Vault)
        target_sources(EACPModelsRenderTests PRIVATE
                VaultGoldenTests.cpp
                "${PROJECT_SOURCE_DIR}/Apps/Vault/VaultExhibits.cpp"
                "${PROJECT_SOURCE_DIR}/Apps/Vault/VaultLook.cpp")
        target_include_directories(EACPModelsRenderTests PRIVATE
                "${PROJECT_SOURCE_DIR}/Apps/Vault")
    endif ()
endif ()

# The building blocks on their own: CPU tests of culling, instance lists,
# shadow fitting and the governor, and renders of the BlocksScene demo's
# scene, which assembles them as a game would. The renders skip without a GPU.
if (TARGET eacp-models-blocks)
    nano_add_executable(EACPModelsBlocksTests
            SOURCES
                BlocksTests.cpp
                BlocksRenderTests.cpp
                BlocksTextureTests.cpp
                TemporalTests.cpp
                TraceTests.cpp
                "${PROJECT_SOURCE_DIR}/Apps/BlocksScene/BlocksSceneView.cpp"
                "${PROJECT_SOURCE_DIR}/Apps/BlocksScene/SceneSurfaceProgram.cpp"
            TARGETS eacp-models-blocks)

    target_compile_definitions(EACPModelsBlocksTests PRIVATE
            EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY="${test_golden_output_directory}")

    # Only where the build compiles the blocks' own shaders ahead of time.
    if (TARGET eacp-models-blocks-shaders)
        target_compile_definitions(EACPModelsBlocksTests PRIVATE
                EACP_MODELS_BLOCKS_PRECOMPILED=1)
    endif ()

    # The tracer on the device. On the web these run as pages in headless
    # Chrome instead (EACPModelsTraceWebTests), node having no WebGPU.
    if (NOT EMSCRIPTEN)
        target_sources(EACPModelsBlocksTests PRIVATE TraceDeviceTests.cpp)
    endif ()
    eacp_models_add_ios_test_bundle(EACPModelsBlocksTests
            com.eacpmodels.blockstests)
endif ()

# Android runs nothing at build time: Run<suite>OnAndroid pushes a suite and
# what it reads to the device or emulator adb reaches, and runs it there.
if (ANDROID)
    find_program(EACP_MODELS_ADB adb
            HINTS "$ENV{ANDROID_HOME}/platform-tools"
                "$ENV{ANDROID_SDK_ROOT}/platform-tools"
                "${ANDROID_NDK}/../../platform-tools")

    if (EACP_MODELS_FETCH_SAMPLE_ASSETS)
        set(android_samples "${sample_directory}")
    endif ()

    foreach (suite EACPModelsTests EACPModelsRenderTests
            EACPModelsBlocksTests)
        if (TARGET ${suite})
            add_custom_target(Run${suite}OnAndroid
                    COMMAND "${CMAKE_COMMAND}"
                        "-DADB=${EACP_MODELS_ADB}"
                        "-DSUITE=$<TARGET_FILE:${suite}>"
                        "-DDEVICE_ROOT=${android_test_root}"
                        "-DASSETS=${PROJECT_SOURCE_DIR}/Assets"
                        "-DSAMPLES=${android_samples}"
                        "-DGOLDENS=${CMAKE_CURRENT_SOURCE_DIR}/Goldens"
                        -P "${CMAKE_CURRENT_SOURCE_DIR}/RunOnAndroid.cmake"
                    DEPENDS ${suite}
                    USES_TERMINAL
                    VERBATIM)
        endif ()
    endforeach ()
endif ()

# The Viewer's hot reload, headless: a half-written model is ignored, the
# complete one replaces it within two seconds and the camera stays put.
if (TARGET Viewer AND NOT EMSCRIPTEN)
    add_test(NAME Viewer.hotReload
            COMMAND Viewer --check-reload
                "${PROJECT_SOURCE_DIR}/Assets/CheckerCube.glb"
                "${PROJECT_SOURCE_DIR}/Assets/MultiMaterial.glb")

    # Save in a real headless Blender with the eacp_live_link add-on, reload in
    # the Viewer in under two seconds with the camera kept. Skipped where no
    # Blender is found (EACP_MODELS_BLENDER, PATH, /Applications).
    find_package(Python3 COMPONENTS Interpreter QUIET)

    if (Python3_Interpreter_FOUND)
        add_test(NAME Viewer.liveLinkBlender
                COMMAND "${Python3_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/Tools/blender/measure_live_link.py"
                    --viewer "$<TARGET_FILE:Viewer>")
        set_tests_properties(Viewer.liveLinkBlender PROPERTIES
                SKIP_RETURN_CODE 77
                TIMEOUT 300)
    endif ()
endif ()

# The Blender-made rig (Tools/blender/make_two_bone_rig.py) through the
# AnimatedCharacter demo's headless check.
if (TARGET AnimatedCharacter AND NOT EMSCRIPTEN)
    add_test(NAME AnimatedCharacter.twoBoneRig
            COMMAND AnimatedCharacter --check
                "${PROJECT_SOURCE_DIR}/Assets/TwoBoneRig.glb")
endif ()

# The metallic x roughness grid and the KHR_materials_* gallery through the
# MaterialShowcase demo's headless check.
if (TARGET MaterialShowcase AND NOT EMSCRIPTEN)
    add_test(NAME MaterialShowcase.check COMMAND MaterialShowcase --check)
endif ()

# The scene assembled from eacp-models-blocks, rendered headlessly.
if (TARGET BlocksScene AND NOT EMSCRIPTEN)
    add_test(NAME BlocksScene.check COMMAND BlocksScene --check)
endif ()

# The workshop Assets/src/Workshop.py generates: its committed export is
# current, and the ClockworkWorkshop demo renders its loop headlessly.
if (TARGET ClockworkWorkshop)
    blender_add_export_freshness_tests(ClockworkWorkshop)

    if (NOT EMSCRIPTEN)
        add_test(NAME ClockworkWorkshop.check COMMAND ClockworkWorkshop --check)
    endif ()
endif ()

# The vault Assets/src/Vault.py generates: its committed export is current,
# and the Vault demo renders its loop headlessly.
if (TARGET Vault)
    blender_add_export_freshness_tests(Vault)

    if (NOT EMSCRIPTEN)
        add_test(NAME Vault.check COMMAND Vault --check)
    endif ()
endif ()

# The web runs the suites under node on the host's file system, so the asset
# paths above resolve, with one ctest entry per group, as eacp registers its
# own; the render suite stands down there, node having no WebGPU device. The
# demos get eacp's headless-Chrome smoke entries: each must start, raise
# nothing and present frames that are more than a clear colour.
if (EMSCRIPTEN)
    eacp_web_link_options(node_link_options NODE_FILESYSTEM)
    set(web_suites "")

    foreach (suite EACPModelsTests EACPModelsRenderTests
            EACPModelsBlocksTests)
        if (TARGET ${suite})
            target_link_options(${suite} PRIVATE ${node_link_options})
            eacp_web_discover_tests(${suite})
            list(APPEND web_suites ${suite})
        endif ()
    endforeach ()

    # The trace kernels on WebGPU: the tracer's device cases, on eacp's
    # compute fallback, as pages in headless Chrome, which is what shows they
    # fit WebGPU's default limits. A page has no file system, and a readback waits on the nested
    # pump, as in eacp's own GPUTests.
    if (TARGET eacp-models-blocks)
        nano_add_executable(EACPModelsTraceWebTests
                SOURCES TraceDeviceTests.cpp
                TARGETS eacp-models-blocks)
        eacp_web_link_options(trace_web_link_options)
        target_link_options(EACPModelsTraceWebTests PRIVATE ${trace_web_link_options})
        target_link_libraries(EACPModelsTraceWebTests PRIVATE eacp-core-nested-pump)
        set_target_properties(EACPModelsTraceWebTests PROPERTIES
                EACP_WEB_NESTED_PUMP TRUE)
        eacp_web_discover_tests(EACPModelsTraceWebTests HEADLESS)
        list(APPEND web_suites EACPModelsTraceWebTests)
    endif ()

    file(WRITE "${CMAKE_BINARY_DIR}/CTestCustom.cmake"
            "set(CTEST_CUSTOM_TESTS_IGNORE ${web_suites})\n")

    foreach (app Viewer MaterialShowcase AnimatedCharacter LitScene BlocksScene
            ClockworkWorkshop Vault)
        if (TARGET ${app})
            eacp_web_add_app_tests(${app} RUN_FOR 3)
        endif ()
    endforeach ()

    # The workshop's and the vault's first frames are the heaviest of the
    # demos' on SwiftShader, where the smoke run waits for them: about twice
    # the others', so they get twice their 60 s.
    foreach (heavy ClockworkWorkshopHeadless VaultHeadless)
        if (TEST ${heavy})
            set_tests_properties(${heavy} PROPERTIES TIMEOUT 120)
        endif ()
    endforeach ()

    if (TARGET MaterialShowcase)
        eacp_web_add_app_tests(MaterialShowcase NAME MaterialShowcaseExtensions
                RUN_FOR 3 ARGUMENTS --extensions)
    endif ()

    # The G-buffer prepass, temporal resolve and auto-exposure passes within
    # WebGPU's default limits.
    if (TARGET Viewer)
        eacp_web_add_app_tests(Viewer NAME ViewerTemporal
                RUN_FOR 3 ARGUMENTS --temporal)
    endif ()

    # The cascaded shadows: a depth array sampled with a comparison on WebGPU.
    if (TARGET BlocksScene)
        eacp_web_add_app_tests(BlocksScene NAME BlocksSceneCascades
                RUN_FOR 3 ARGUMENTS --cascades)
    endif ()

    # LitScene's web build embeds the room, so its smoke run draws its sun,
    # spot and point light shadows rather than the stand-in grid.
    if (TEST LitSceneHeadless)
        get_test_property(LitSceneHeadless FAIL_REGULAR_EXPRESSION failures)
        set_tests_properties(LitSceneHeadless PROPERTIES
                FAIL_REGULAR_EXPRESSION "${failures};no LitRoom.glb found")
    endif ()

    # The Viewer again, as a test harness with the instancing and
    # KHR_materials_* samples and the lit room embedded in its page's file
    # system, so headless Chrome draws each one, and some with shadows on.
    if (TARGET Viewer AND EACP_MODELS_FETCH_SAMPLE_ASSETS)
        add_executable(ViewerSamples "${PROJECT_SOURCE_DIR}/Apps/Viewer/Main.cpp")
        target_link_libraries(ViewerSamples PRIVATE eacp-models-render)
        set_default_target_setting(ViewerSamples)
        eacp_web_executable(ViewerSamples NO_GALLERY)

        set(web_sample_files "")

        foreach (sample SimpleInstancing EmissiveStrengthTest UnlitTest
                ClearCoatTest SpecularTest TransmissionTest
                TransmissionRoughnessTest AttenuationTest IORTestGrid)
            list(APPEND web_sample_files "${sample_directory}/${sample}.glb")
        endforeach ()

        list(APPEND web_sample_files "${PROJECT_SOURCE_DIR}/Assets/LitRoom.glb")
        set(web_sample_tests "")

        foreach (file ${web_sample_files})
            get_filename_component(sample "${file}" NAME_WE)
            target_link_options(ViewerSamples PRIVATE
                    "--embed-file=${file}@/samples/${sample}.glb")
            set_property(TARGET ViewerSamples APPEND PROPERTY LINK_DEPENDS "${file}")
            eacp_web_add_app_tests(ViewerSamples NAME Viewer${sample}
                    RUN_FOR 3 ARGUMENTS /samples/${sample}.glb)
            list(APPEND web_sample_tests Viewer${sample}Headless)
        endforeach ()

        foreach (sample SimpleInstancing LitRoom TransmissionTest ClearCoatTest)
            eacp_web_add_app_tests(ViewerSamples NAME ViewerShadowed${sample}
                    RUN_FOR 3 ARGUMENTS --shadows /samples/${sample}.glb)
            list(APPEND web_sample_tests ViewerShadowed${sample}Headless)
        endforeach ()

        foreach (name ${web_sample_tests})
            if (TEST ${name})
                get_test_property(${name} FAIL_REGULAR_EXPRESSION failures)
                set_tests_properties(${name} PROPERTIES
                        FAIL_REGULAR_EXPRESSION "${failures};Viewer: failed to load")
            endif ()
        endforeach ()
    endif ()

    # The golden scenes (GoldenScenes.cpp) drawn in a page, its canvas read
    # back and compared with the desktop goldens, which it embeds with the
    # models: one headless-Chrome entry per golden, and GoldenPage-run (or
    # Launch.mjs browser) to open one in any browser.
    if (TARGET eacp-models-render)
        add_executable(GoldenPage GoldenPage.cpp GoldenImages.cpp GoldenScenes.cpp)
        target_link_libraries(GoldenPage PRIVATE eacp-models-render)
        set_default_target_setting(GoldenPage)
        eacp_web_executable(GoldenPage NO_GALLERY)
        target_link_options(GoldenPage PRIVATE
                "--pre-js=${CMAKE_CURRENT_SOURCE_DIR}/GoldenPage.js")
        set_property(TARGET GoldenPage APPEND PROPERTY LINK_DEPENDS
                "${CMAKE_CURRENT_SOURCE_DIR}/GoldenPage.js")

        target_compile_definitions(GoldenPage PRIVATE
                EACP_MODELS_OWN_ASSET_DIRECTORY="/assets"
                EACP_MODELS_GOLDEN_DIRECTORY="/goldens"
                EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY="/golden-output")

        set(golden_page_files "")

        foreach (asset CheckerCube MultiMaterial LitRoom)
            list(APPEND golden_page_files
                    "${PROJECT_SOURCE_DIR}/Assets/${asset}.glb@/assets/${asset}.glb")
        endforeach ()

        set(golden_names MaterialGridStudio MaterialGridDirectOnly CheckerCube
                MultiMaterial ShadowedCube LitRoom)

        if (EACP_MODELS_FETCH_SAMPLE_ASSETS)
            target_compile_definitions(GoldenPage PRIVATE
                    EACP_MODELS_SAMPLE_DIRECTORY="/samples")
            set(golden_samples EmissiveStrengthTest UnlitTest ClearCoatTest
                    SpecularTest TransmissionTest IORTestGrid AttenuationTest)

            foreach (sample ${golden_samples})
                list(APPEND golden_page_files
                        "${sample_directory}/${sample}.glb@/samples/${sample}.glb")
            endforeach ()

            list(APPEND golden_names ${golden_samples})
        endif ()

        file(GLOB golden_pngs CONFIGURE_DEPENDS
                "${CMAKE_CURRENT_SOURCE_DIR}/Goldens/*/*.png")
        list(APPEND golden_page_files "${CMAKE_CURRENT_SOURCE_DIR}/Goldens@/goldens")

        foreach (entry ${golden_page_files})
            target_link_options(GoldenPage PRIVATE "--embed-file=${entry}")
            string(REGEX REPLACE "@.*$" "" file "${entry}")

            if (NOT IS_DIRECTORY "${file}")
                set_property(TARGET GoldenPage APPEND PROPERTY LINK_DEPENDS "${file}")
            endif ()
        endforeach ()

        set_property(TARGET GoldenPage APPEND PROPERTY LINK_DEPENDS ${golden_pngs})

        if (EACP_WEB_CHROME)
            foreach (name ${golden_names})
                eacp_web_launch_command(command GoldenPage headless
                        ARGUMENTS ${name})
                add_test(NAME WebGolden.${name}
                        COMMAND ${command}
                        WORKING_DIRECTORY "$<TARGET_FILE_DIR:GoldenPage>")
                set_tests_properties(WebGolden.${name} PROPERTIES
                        FAIL_REGULAR_EXPRESSION "Aborted;aborted:;Assertion failed;WebGPU: ;page error: ;unhandled rejection: "
                        TIMEOUT 60)
            endforeach ()
        endif ()
    endif ()
endif ()
