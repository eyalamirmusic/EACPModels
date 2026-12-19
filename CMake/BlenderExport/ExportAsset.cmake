# cmake -DRECIPE=<file> -P ExportAsset.cmake
#
# The build step of blender_export_assets for one source. RECIPE sets
# BLENDER_EXECUTABLE, ASSET_SOURCE, ASSET_DEPENDS, ASSET_OPTIONS,
# ASSET_ENCODERS, BASISU_EXECUTABLE (where ASSET_ENCODERS has basisu),
# EXPORT_SCRIPT, ASSET_OUTPUT (the build tree's .glb) and ASSET_COMMITTED
# (the committed .glb, or empty). Blender runs only when neither .glb records
# the provenance an export would record now; whichever is current is then
# copied over the other. The generator finds basisu through
# EACP_MODELS_BASISU, and the version it must report through
# EACP_MODELS_BASISU_VERSION.

include("${CMAKE_CURRENT_LIST_DIR}/AssetProvenance.cmake")
include("${RECIPE}")

blender_expected_provenance(expected
        SOURCE "${ASSET_SOURCE}"
        EXPORT_SCRIPT "${EXPORT_SCRIPT}"
        DEPENDS ${ASSET_DEPENDS}
        OPTIONS ${ASSET_OPTIONS}
        ENCODERS ${ASSET_ENCODERS})

function(blender_is_current out_var glb)
    blender_read_recorded_provenance(recorded "${glb}")

    if (recorded STREQUAL "")
        set(${out_var} FALSE PARENT_SCOPE)
        return()
    endif ()

    blender_provenance_differences(differences "${expected}" "${recorded}")

    if (differences STREQUAL "")
        set(${out_var} TRUE PARENT_SCOPE)
    else ()
        set(${out_var} FALSE PARENT_SCOPE)
    endif ()
endfunction()

function(blender_run_export)
    set(partial "${ASSET_OUTPUT}.partial.glb")
    set(provenance_file "${ASSET_OUTPUT}.provenance.json")
    file(REMOVE "${partial}")
    file(WRITE "${provenance_file}" "${expected}")

    cmake_path(GET ASSET_SOURCE EXTENSION LAST_ONLY extension)
    string(TOLOWER "${extension}" extension)

    # A generator script builds its scene in an empty one, then the exporter
    # writes it out in the same Blender.
    if (extension STREQUAL ".py")
        set(scene
                --python-exit-code 1
                --python-expr
                "__import__('bpy').ops.wm.read_factory_settings(use_empty=True)"
                --python "${ASSET_SOURCE}")
    else ()
        set(scene "${ASSET_SOURCE}" --python-exit-code 1)
    endif ()

    set(encoder_environment "")

    if (BASISU_EXECUTABLE)
        include("${CMAKE_CURRENT_LIST_DIR}/../Basisu.cmake")
        list(APPEND encoder_environment
                "EACP_MODELS_BASISU=${BASISU_EXECUTABLE}"
                "EACP_MODELS_BASISU_VERSION=${EACP_MODELS_BASISU_VERSION}")
    endif ()

    execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env PYTHONDONTWRITEBYTECODE=1
                ${encoder_environment}
                "${BLENDER_EXECUTABLE}" -b --factory-startup ${scene}
                --python "${EXPORT_SCRIPT}"
                -- "${partial}" --provenance-file "${provenance_file}"
                ${ASSET_OPTIONS}
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output)

    file(REMOVE "${provenance_file}")

    if (NOT result EQUAL 0 OR NOT EXISTS "${partial}")
        string(LENGTH "${output}" length)

        if (length GREATER 4000)
            math(EXPR start "${length} - 4000")
            string(SUBSTRING "${output}" ${start} -1 output)
        endif ()

        file(REMOVE "${partial}")
        cmake_path(GET ASSET_SOURCE FILENAME name)
        message(FATAL_ERROR
                "Blender (${BLENDER_EXECUTABLE}) failed to export ${name} "
                "(exit ${result}):\n${output}")
    endif ()

    file(RENAME "${partial}" "${ASSET_OUTPUT}")
endfunction()

blender_is_current(output_is_current "${ASSET_OUTPUT}")

if (NOT output_is_current)
    set(committed_is_current FALSE)

    if (ASSET_COMMITTED)
        blender_is_current(committed_is_current "${ASSET_COMMITTED}")
    endif ()

    if (committed_is_current)
        file(COPY_FILE "${ASSET_COMMITTED}" "${ASSET_OUTPUT}")
    else ()
        blender_run_export()
    endif ()
endif ()

if (ASSET_COMMITTED)
    file(COPY_FILE "${ASSET_OUTPUT}" "${ASSET_COMMITTED}" ONLY_IF_DIFFERENT)
endif ()

# Up to date for the build tool even when nothing above wrote it.
file(TOUCH "${ASSET_OUTPUT}")
