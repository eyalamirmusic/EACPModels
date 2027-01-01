set(CMAKE_FOLDER Tests)

find_package(NanoTest REQUIRED)

set(NANO_TEST_GROUP_BY PREFIX)
set(CMAKE_UNITY_BUILD ${EACP_UNITY_BUILD_TESTS})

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

# Each suite's groups labelled `nightly`, which CI runs only on its nightly
# schedule: those that take over 2 s on a CI runner. A pattern matches whole
# groups, as NanoTest splits a partly labelled one into an entry per case.
# Each suite's entries have a prefix, so that group names shared between suites
# stay distinct and a label on one never reaches another.
set(models_nightly_groups LiveModel PhysicsGetUp PhysicsRecovery)
list(JOIN models_nightly_groups "|" models_nightly_alternatives)

nano_add_executable(EACPModelsTests
        SOURCES
            AnimationTests.cpp
            AntialiasingTests.cpp
            BlenderTests.cpp
            BodyChecksTests.cpp
            BodyRestTests.cpp
            BoundedTasksTests.cpp
            Bounds.cpp
            BuildExportTests.cpp
            BundledAssetsTests.cpp
            CompactExportTests.cpp
            EnvironmentTests.cpp
            ExtensionTests.cpp
            GameMetadataTests.cpp
            GltfImporter.cpp
            HairSwingTests.cpp
            HandLifeTests.cpp
            HumanPerformerTests.cpp
            HumanoidBonesTests.cpp
            IdleLifeTests.cpp
            ImageDecode.cpp
            KhronosMaterials.cpp
            LayeredMaterialTests.cpp
            LevelOfDetailTests.cpp
            LibraryHelpers.cpp
            LightsAndUvTransform.cpp
            LiveModelTests.cpp
            LivingGazeTests.cpp
            LoadSequenceTests.cpp
            MaterialExtensionTests.cpp
            MeshExtractionTests.cpp
            MeshProcessingTests.cpp
            ModelFormatTests.cpp
            ModelMergingTests.cpp
            MotionChecksTests.cpp
            MotionKeysTests.cpp
            MotionTakeTests.cpp
            ObjImporterTests.cpp
            OwnAssets.cpp
            PerformanceTests.cpp
            PhysicsBoxTests.cpp
            PhysicsChainTests.cpp
            PhysicsJointTests.cpp
            PhysicsTests.cpp
            PoseEvaluationTests.cpp
            PoseRecordingTests.cpp
            PoseShaperTests.cpp
            PoseTransitionTests.cpp
            ProceduralTests.cpp
            RagdollCastTests.cpp
            RagdollHitTests.cpp
            RagdollRecoveryTests.cpp
            RagdollTests.cpp
            RestBearingTests.cpp
            RestPoseTests.cpp
            ShadowMathsTests.cpp
            StagingTests.cpp
            TakeAnalysisTests.cpp
            TextureTests.cpp
        TARGETS eacp-models
        TEST_PREFIX "Models."
        NIGHTLY_MATCHING "^(${models_nightly_alternatives})/")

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

    # Nightly for the same reason: it configures and builds a whole project.
    set_property(TEST BlenderExport.committedWithoutBlender
            APPEND PROPERTY LABELS nightly)
endif ()

option(EACP_MODELS_FETCH_SAMPLE_ASSETS "Test pinned Khronos glTF samples" ON)
if (EACP_MODELS_FETCH_SAMPLE_ASSETS)
    include(SampleAssets)
endif ()

if (TARGET eacp-models-render)
    # The groups CI runs only on its nightly schedule: over 2 s on a CI runner.
    set(render_nightly_groups AnimatedRender AreaLightGolden Culling
            DrawCulling EnvironmentDevice Exposure ExtensionGolden Fog
            FrameReadout GBuffer Golden Grading Instancing KhronosRender
            LayeredGolden Lens LiveSky LoadingScreen MaterialExtensionRender
            ModelImageView Particles PbrRender PrecompiledShaders RainOnGlass
            ReflectionProbe Render ScenePass ScreenOcclusionRender
            SettingsOverlay ShadowCulling ShadowReuse Shadows SkinShading
            SkinSpread Skinning Temporal TraceRender TracedRender TracingSwitch
            Transmission Upscaling Water WaterFloor WaterMotion WaterSurface
            Weather WeatherMotion WeatherWater Wind)
    list(JOIN render_nightly_groups "|" render_nightly_alternatives)

    nano_add_executable(EACPModelsRenderTests
            SOURCES
                AdaptiveQualityTests.cpp
                AnimatedRenderTests.cpp
                CullingRenderTests.cpp
                EnvironmentRenderTests.cpp
                FrameMonitorTests.cpp
                GoldenImages.cpp
                GoldenRenderTests.cpp
                GoldenScenes.cpp
                HeadLookCameraTests.cpp
                InstancingRenderTests.cpp
                KhronosMaterialRenderTests.cpp
                LensRenderTests.cpp
                LibraryRenderHelpers.cpp
                LiveSkyRenderTests.cpp
                MaterialExtensionRenderTests.cpp
                ParticleRenderTests.cpp
                PbrRenderTests.cpp
                ReflectionProbeRenderTests.cpp
                RenderResolutionTests.cpp
                RenderTests.cpp
                ScenePassTests.cpp
                ScreenOcclusionRenderTests.cpp
                SequenceTests.cpp
                ShadowRenderTests.cpp
                SkinShadingRenderTests.cpp
                SkinSpreadRenderTests.cpp
                SkinningRenderTests.cpp
                TemporalRenderTests.cpp
                TouchNavigationTests.cpp
                TraceRenderTests.cpp
                TracedRenderTests.cpp
                TracingSwitchTests.cpp
                TransmissionRenderTests.cpp
                WaterRenderTests.cpp
                WaterSurfaceRenderTests.cpp
                WeatherRenderTests.cpp
                WindRenderTests.cpp
            TARGETS eacp-models-render eacp-test-support
            TEST_PREFIX "Render."
            NIGHTLY_MATCHING "^(${render_nightly_alternatives})/")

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

    # The on-screen settings, driven with made-up mouse events and no window.
    if (EACP_HAS_TEXT)
        target_sources(EACPModelsRenderTests PRIVATE
                FrameReadoutTests.cpp
                LoadingScreenTests.cpp
                SettingsOverlayTests.cpp)
        target_link_libraries(EACPModelsRenderTests PRIVATE eacp-models-ui)
    endif ()
endif ()

# The building blocks on their own: CPU tests of culling, instance lists,
# shadow fitting and the governor, and renders of the BlocksScene demo's
# scene, which assembles them as a game would. The renders skip without a GPU.
if (TARGET eacp-models-blocks)
    # The groups CI runs only on its nightly schedule: over 2 s on a CI runner.
    set(blocks_nightly_groups Atmosphere AtmosphereRender BlocksBloom
            BlocksMotionBlur BlocksParticles BlocksRender BlocksScaledTarget
            BlocksUpscaling Caustics Effects Exposure GlobalIllumination
            ParticleSystemRender RippleRender SurfaceMarks TraceDevice)
    list(JOIN blocks_nightly_groups "|" blocks_nightly_alternatives)

    nano_add_executable(EACPModelsBlocksTests
            SOURCES
                AtmosphereRenderTests.cpp
                AtmosphereTests.cpp
                BlocksTests.cpp
                BlocksRenderTests.cpp
                BlocksTextureTests.cpp
                CausticTests.cpp
                CircuitWorldTests.cpp
                EffectTests.cpp
                ExposureRenderTests.cpp
                ParticleSystemRenderTests.cpp
                ParticleTests.cpp
                QualityGovernorTests.cpp
                RippleRenderTests.cpp
                ScaledTargetTests.cpp
                ScreenOcclusionTests.cpp
                ShelterTests.cpp
                SoftSpotShadowTests.cpp
                SurfaceMarkTests.cpp
                TemporalTests.cpp
                TraceTests.cpp
                WaterTests.cpp
                "${PROJECT_SOURCE_DIR}/Apps/BlocksScene/BlocksSceneView.cpp"
                "${PROJECT_SOURCE_DIR}/Apps/BlocksScene/SceneSurfaceProgram.cpp"
            TARGETS eacp-models-blocks
            TEST_PREFIX "Blocks."
            NIGHTLY_MATCHING "^(${blocks_nightly_alternatives})/")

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
        target_sources(EACPModelsBlocksTests PRIVATE
                GlobalIlluminationTests.cpp
                TraceDeviceTests.cpp)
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

# The web runs the suites under node on the host's file system, so the asset
# paths above resolve, with one ctest entry per group, as eacp registers its
# own; the render suite stands down there, node having no WebGPU device.
#
# The groups CI runs only on its nightly schedule: over 2 s on a CI runner.
# They differ from the native lists, being what is slow on the web.
#
# The Chrome suites register ahead of the node ones: web entries have no suite
# prefix, and ctest labels every entry of a name registered so far, so a label
# on a Chrome entry would otherwise reach its fast node namesake.
if (EMSCRIPTEN)
    set(EACPModelsTests_web_nightly_groups HairSwing HairSwingTiming HandLife
            HumanLayers HumanPerformer HumanStance IdleLife Khronos
            KhronosMaterials LivingGaze MaterialExtensions OwnAssets
            Physics PhysicsBoxes PhysicsCast PhysicsGetUp PhysicsRagdoll
            PhysicsRecovery PhysicsSettling Quantization SkinWrap Staging)
    set(EACPModelsRenderTests_web_nightly_groups FrameReadout SettingsOverlay)
    set(EACPModelsBlocksTests_web_nightly_groups Atmosphere BlocksHair
            BlocksWater QualityGovernor)
    set(trace_web_nightly_groups TraceDevice)
    set(probe_web_nightly_groups EnvironmentDevice ReflectionProbe)
    set(web_suites "")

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
                EACP_WEB_NESTED_PUMP TRUE
                EACP_WEB_NIGHTLY_GROUPS "${trace_web_nightly_groups}")
        eacp_web_discover_tests(EACPModelsTraceWebTests HEADLESS)
        list(APPEND web_suites EACPModelsTraceWebTests)
    endif ()

    # The prefiltered cubes on WebGPU, which fills their levels without GPU
    # mip generation, as pages like the tracer's.
    if (TARGET eacp-models-render)
        nano_add_executable(EACPModelsProbeWebTests
                SOURCES EnvironmentRenderTests.cpp ReflectionProbeRenderTests.cpp
                TARGETS eacp-models-render eacp-test-support)
        eacp_web_link_options(probe_web_link_options)
        target_link_options(EACPModelsProbeWebTests PRIVATE ${probe_web_link_options})
        target_link_libraries(EACPModelsProbeWebTests PRIVATE eacp-core-nested-pump)
        set_target_properties(EACPModelsProbeWebTests PROPERTIES
                EACP_WEB_NESTED_PUMP TRUE
                EACP_WEB_NIGHTLY_GROUPS "${probe_web_nightly_groups}")
        eacp_web_discover_tests(EACPModelsProbeWebTests HEADLESS)
        list(APPEND web_suites EACPModelsProbeWebTests)
    endif ()

    eacp_web_link_options(node_link_options NODE_FILESYSTEM)

    foreach (suite EACPModelsTests EACPModelsRenderTests
            EACPModelsBlocksTests)
        if (TARGET ${suite})
            target_link_options(${suite} PRIVATE ${node_link_options})
            target_link_libraries(${suite} PRIVATE eacp-core-nested-pump)
            set_target_properties(${suite} PROPERTIES
                    EACP_WEB_NESTED_PUMP TRUE
                    EACP_WEB_NIGHTLY_GROUPS "${${suite}_web_nightly_groups}")
            eacp_web_discover_tests(${suite})
            list(APPEND web_suites ${suite})
        endif ()
    endforeach ()

    file(WRITE "${CMAKE_BINARY_DIR}/CTestCustom.cmake"
            "set(CTEST_CUSTOM_TESTS_IGNORE ${web_suites})\n")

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

        # Each page's SwiftShader spreads its draws over every core, so pages
        # side by side slow each other far more than they gain: six at once on
        # four cores take three to four times as long each. Three processors
        # apiece lets `ctest -j 6` run two at a time, which takes about as long
        # overall.
        #
        # Nearly all of a page's time is SwiftShader compiling the pipelines of
        # its first frame, which takes the heaviest scenes 30 seconds or more on
        # a CI runner, hence a longer deadline than a GPU needs. The launcher's
        # own limit is 120 seconds, and ctest's is above both so that whichever
        # is hit reports why.
        if (EACP_WEB_CHROME)
            foreach (name ${golden_names})
                eacp_web_launch_command(command GoldenPage headless
                        ARGUMENTS ${name} --timeout 90)
                add_test(NAME WebGolden.${name}
                        COMMAND ${command}
                        WORKING_DIRECTORY "$<TARGET_FILE_DIR:GoldenPage>")
                set_tests_properties(WebGolden.${name} PROPERTIES
                        FAIL_REGULAR_EXPRESSION "Aborted;aborted:;Assertion failed;WebGPU: ;page error: ;unhandled rejection: "
                        TIMEOUT 150
                        PROCESSORS 3
                        LABELS nightly)
            endforeach ()
        endif ()
    endif ()
endif ()
