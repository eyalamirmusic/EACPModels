# cmake -DMODE=<mode> -DROOT=<repo> -DFIXTURES=<dir> -DSCRATCH=<dir>
#       -DGENERATOR=<generator> [-DMAKE_PROGRAM=<path>] [-DBLENDER=<path>]
#       [-DBLEND_SOURCE=<file>] -P RunExportProjectTest.cmake
#
# Configures and builds Project/, which calls blender_export_assets, in
# SCRATCH, and checks what it did. Modes:
#
# - committedWithoutBlender: no Blender, a committed Box.glb: the build uses
#   it and leaves it alone, and its freshness test, registered by the export
#   call's FRESHNESS_TEST or by blender_add_export_freshness_tests in another
#   directory, passes.
# - missingWithoutBlender: no Blender, nothing committed: configuring fails
#   and says why.
# - exportWithBlender: exports Box.py and BLEND_SOURCE with BLENDER, writes
#   the committed copies, does nothing on a second build, exports again when
#   a source or the options change (recording the options), and copies a
#   current committed .glb rather than run Blender. Exits 77 (skipped) without BLENDER.

include("${ROOT}/CMake/BlenderExport/AssetProvenance.cmake")

set(sources "${SCRATCH}/Sources")
set(committed "${SCRATCH}/Committed")
set(build "${SCRATCH}/Build")

function(fail)
    string(JOIN "" text ${ARGN})
    message(FATAL_ERROR "${MODE}: ${text}")
endfunction()

# Runs a command, keeping its result and output in <prefix>_result and
# <prefix>_output.
function(run prefix)
    execute_process(COMMAND ${ARGN}
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output)
    set(${prefix}_result "${result}" PARENT_SCOPE)
    set(${prefix}_output "${output}" PARENT_SCOPE)
endfunction()

function(configure_project)
    set(arguments -G "${GENERATOR}")

    if (MAKE_PROGRAM)
        list(APPEND arguments "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
    endif ()

    string(REPLACE ";" "\\;" asset_sources "${ASSET_SOURCES}")
    string(REPLACE ";" "\\;" asset_options "${ASSET_OPTIONS}")
    run(configure "${CMAKE_COMMAND}" -S "${ROOT}/Tests/BuildExport/Project"
            -B "${build}" ${arguments}
            "-DEACP_MODELS_ROOT=${ROOT}"
            "-DSOURCE_DIRECTORY=${sources}"
            "-DCOMMITTED_DIRECTORY=${committed}"
            "-DASSET_SOURCES=${asset_sources}"
            "-DASSET_OPTIONS=${asset_options}"
            ${ARGN})
    set(configure_result "${configure_result}" PARENT_SCOPE)
    set(configure_output "${configure_output}" PARENT_SCOPE)
endfunction()

function(configure_project_or_fail)
    configure_project(${ARGN})

    if (NOT configure_result EQUAL 0)
        fail("configuring failed:\n${configure_output}")
    endif ()
endfunction()

function(build_project_or_fail out_var)
    run(build "${CMAKE_COMMAND}" --build "${build}")

    if (NOT build_result EQUAL 0)
        fail("the build failed:\n${build_output}")
    endif ()

    set(${out_var} "${build_output}" PARENT_SCOPE)
endfunction()

function(expect_used_assets)
    file(READ "${build}/exported-assets.txt" used)

    if (NOT used STREQUAL "${ARGN}")
        fail("the build uses '${used}', not '${ARGN}'")
    endif ()
endfunction()

function(expect_records_source glb source)
    blender_read_recorded_provenance(recorded "${glb}")

    if (recorded STREQUAL "")
        fail("${glb} records no provenance")
    endif ()

    blender_hash_asset_source(source_hash "${source}")
    string(JSON recorded_hash GET "${recorded}" sourceSha256)
    string(JSON blender_version GET "${recorded}" blenderVersion)

    if (NOT recorded_hash STREQUAL source_hash)
        fail("${glb} records ${recorded_hash}, not ${source}'s ${source_hash}")
    endif ()

    if (blender_version STREQUAL "")
        fail("${glb} records no Blender version")
    endif ()
endfunction()

function(expect_same_file first second)
    file(SHA256 "${first}" first_hash)
    file(SHA256 "${second}" second_hash)

    if (NOT first_hash STREQUAL second_hash)
        fail("${first} and ${second} differ")
    endif ()
endfunction()

file(REMOVE_RECURSE "${SCRATCH}")
file(MAKE_DIRECTORY "${sources}" "${committed}")
file(COPY_FILE "${FIXTURES}/Box.py" "${sources}/Box.py")
set(ASSET_SOURCES Box.py)

if (MODE STREQUAL "committedWithoutBlender")
    file(COPY_FILE "${FIXTURES}/Box.glb" "${committed}/Box.glb")
    configure_project_or_fail(-DEACP_MODELS_EXPORT_ASSETS=OFF)
    expect_used_assets("${committed}/Box.glb")
    build_project_or_fail(output)
    expect_same_file("${FIXTURES}/Box.glb" "${committed}/Box.glb")

    # The committed Box.glb is current, so its freshness test passes, whether
    # the export call registers it or a separate call in Tests/ does.
    foreach (way keyword separate)
        configure_project_or_fail(-DEACP_MODELS_EXPORT_ASSETS=OFF
                -DFRESHNESS_TESTS=${way})
        run(ctest "${CMAKE_CTEST_COMMAND}" --test-dir "${build}"
                --output-on-failure)

        if (NOT ctest_result EQUAL 0
            OR NOT ctest_output MATCHES "BlenderAssetFreshness\\.Assets\\.Box")
            fail("the freshness test registered the ${way} way did not "
                    "pass:\n${ctest_output}")
        endif ()
    endforeach ()
elseif (MODE STREQUAL "missingWithoutBlender")
    configure_project(-DEACP_MODELS_EXPORT_ASSETS=OFF)

    if (configure_result EQUAL 0)
        fail("configuring succeeded with nothing to use for Box.glb")
    endif ()

    if (NOT configure_output MATCHES "no[ \n]+committed[ \n]+Box\\.glb")
        fail("configuring failed without saying why:\n${configure_output}")
    endif ()
elseif (MODE STREQUAL "exportWithBlender")
    if (NOT BLENDER)
        message(STATUS "No Blender: skipped")
        cmake_language(EXIT 77)
    endif ()

    if (BLEND_SOURCE)
        cmake_path(GET BLEND_SOURCE FILENAME blend_name)
        cmake_path(GET BLEND_SOURCE STEM blend_stem)
        file(COPY_FILE "${BLEND_SOURCE}" "${sources}/${blend_name}")
        list(APPEND ASSET_SOURCES "${blend_name}")
    endif ()

    configure_project_or_fail("-DBLENDER_EXECUTABLE=${BLENDER}")

    set(exported "${build}/BlenderExports/Assets")
    set(expected_assets "${exported}/Box.glb")

    if (BLEND_SOURCE)
        list(APPEND expected_assets "${exported}/${blend_stem}.glb")
    endif ()

    expect_used_assets("${expected_assets}")

    build_project_or_fail(first_build)

    if (NOT first_build MATCHES "Exporting Box\\.glb")
        fail("the first build exported nothing:\n${first_build}")
    endif ()

    expect_records_source("${committed}/Box.glb" "${sources}/Box.py")
    expect_same_file("${exported}/Box.glb" "${committed}/Box.glb")

    if (BLEND_SOURCE)
        expect_records_source("${committed}/${blend_stem}.glb"
                "${sources}/${blend_name}")
    endif ()

    build_project_or_fail(second_build)

    if (second_build MATCHES "Exporting")
        fail("a second build exported again:\n${second_build}")
    endif ()

    file(APPEND "${sources}/Box.py" "\n# Changed by the test.\n")
    build_project_or_fail(changed_build)

    if (NOT changed_build MATCHES "Exporting Box\\.glb")
        fail("changing Box.py exported nothing:\n${changed_build}")
    endif ()

    if (BLEND_SOURCE AND changed_build MATCHES "Exporting ${blend_stem}\\.glb")
        fail("changing Box.py exported ${blend_stem}.glb too")
    endif ()

    expect_records_source("${committed}/Box.glb" "${sources}/Box.py")

    # Other export options: Box.glb is exported again with them, and records
    # them. The .blend has shown what it is here for, so it leaves the list
    # rather than start another Blender beside Box.py's.
    if (BLEND_SOURCE)
        list(REMOVE_ITEM ASSET_SOURCES "${blend_name}")
    endif ()

    set(ASSET_OPTIONS --quantize --lod-ratios 0.5)
    configure_project_or_fail("-DBLENDER_EXECUTABLE=${BLENDER}")
    build_project_or_fail(options_build)

    if (NOT options_build MATCHES "Exporting Box\\.glb")
        fail("changing the options exported nothing:\n${options_build}")
    endif ()

    blender_read_recorded_provenance(recorded "${committed}/Box.glb")
    string(JSON recorded_options GET "${recorded}" options)
    string(REGEX REPLACE "[ \n]" "" recorded_options "${recorded_options}")

    if (NOT recorded_options STREQUAL "[\"--quantize\",\"--lod-ratios\",\"0.5\"]")
        fail("Box.glb records the options ${recorded_options}")
    endif ()

    file(STRINGS "${committed}/Box.glb" quantized REGEX "KHR_mesh_quantization")
    file(STRINGS "${committed}/Box.glb" levels REGEX "MSFT_lod")

    if (NOT quantized OR NOT levels)
        fail("Box.glb was not exported with --quantize --lod-ratios 0.5")
    endif ()

    # A Blender that cannot export: the committed copies are current, so the
    # build copies them and never starts it.
    file(REMOVE_RECURSE "${exported}")
    configure_project_or_fail("-DBLENDER_EXECUTABLE=${CMAKE_COMMAND}")
    build_project_or_fail(copied_build)
    expect_same_file("${exported}/Box.glb" "${committed}/Box.glb")
else ()
    fail("unknown mode")
endif ()

file(REMOVE_RECURSE "${SCRATCH}")
