# The Basis Universal release this project transcodes with
# (ImportDependencies.cmake) and encodes its KTX2 textures with
# (blender_export_assets' ENCODERS basisu): the tag both build from, and the
# version its basisu tool reports.
#
# The encoder is not built with the project. Build it once per machine that
# exports with Blender:
#
#     cmake -P Tools/basisu/BuildBasisu.cmake
#
# which installs it at EACP_MODELS_BASISU_DEFAULT_LOCATION. Usable from
# cmake -P scripts as well as from a project.

set(EACP_MODELS_BASISU_TAG v2_50)
set(EACP_MODELS_BASISU_VERSION 2.50.0)

if (CMAKE_HOST_WIN32)
    set(eacp_models_basisu_home "$ENV{LOCALAPPDATA}")
    set(eacp_models_basisu_name basisu.exe)
else ()
    set(eacp_models_basisu_home "$ENV{HOME}/.local/share")
    set(eacp_models_basisu_name basisu)
endif ()

file(TO_CMAKE_PATH "${eacp_models_basisu_home}" eacp_models_basisu_home)
set(EACP_MODELS_BASISU_PREFIX
        "${eacp_models_basisu_home}/eacp-models/basisu-${EACP_MODELS_BASISU_TAG}")
set(EACP_MODELS_BASISU_DEFAULT_LOCATION
        "${EACP_MODELS_BASISU_PREFIX}/bin/${eacp_models_basisu_name}")

# The version a basisu executable reports, or empty when it does not run.
function(eacp_models_basisu_version out_var executable)
    set(${out_var} "" PARENT_SCOPE)

    execute_process(COMMAND "${executable}" -version
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output
            TIMEOUT 30)

    if (result EQUAL 0 AND output MATCHES "System v([0-9]+\\.[0-9]+\\.[0-9]+)")
        set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    endif ()
endfunction()
