# cmake [-DPREFIX=<dir>] -P Tools/basisu/BuildBasisu.cmake
#
# Builds Basis Universal's basisu encoder at the release this project pins
# (CMake/Basisu.cmake) and installs it as <PREFIX>/bin/basisu, by default
# EACP_MODELS_BASISU_DEFAULT_LOCATION, where blender_export_assets looks for
# it. Needs git, a C++ compiler and Ninja or the platform's default generator.

include("${CMAKE_CURRENT_LIST_DIR}/../../CMake/Basisu.cmake")

if (NOT PREFIX)
    set(PREFIX "${EACP_MODELS_BASISU_PREFIX}")
endif ()

set(source "${PREFIX}/src")
set(build "${PREFIX}/build")

function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result)

    if (NOT result EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "Failed (${result}): ${command}")
    endif ()
endfunction()

if (NOT EXISTS "${source}/CMakeLists.txt")
    file(REMOVE_RECURSE "${source}")
    run(git clone --depth 1 --branch ${EACP_MODELS_BASISU_TAG}
            https://github.com/BinomialLLC/basis_universal.git "${source}")
endif ()

set(generator "")
find_program(ninja ninja)

if (ninja)
    set(generator -G Ninja)
endif ()

run("${CMAKE_COMMAND}" -S "${source}" -B "${build}" ${generator}
        -DCMAKE_BUILD_TYPE=Release
        -DBASISU_EXAMPLES=OFF)
run("${CMAKE_COMMAND}" --build "${build}" --config Release --target basisu)

file(GLOB_RECURSE built LIST_DIRECTORIES false
        "${source}/bin/${eacp_models_basisu_name}"
        "${build}/${eacp_models_basisu_name}"
        "${build}/*/${eacp_models_basisu_name}")

if (NOT built)
    message(FATAL_ERROR "The build left no ${eacp_models_basisu_name} in "
            "${source}/bin or ${build}")
endif ()

list(GET built 0 built)
file(MAKE_DIRECTORY "${PREFIX}/bin")
file(COPY_FILE "${built}" "${PREFIX}/bin/${eacp_models_basisu_name}")
file(CHMOD "${PREFIX}/bin/${eacp_models_basisu_name}"
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
        GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

eacp_models_basisu_version(version "${PREFIX}/bin/${eacp_models_basisu_name}")

if (NOT version STREQUAL EACP_MODELS_BASISU_VERSION)
    message(FATAL_ERROR "${PREFIX}/bin/${eacp_models_basisu_name} reports "
            "version '${version}', not ${EACP_MODELS_BASISU_VERSION}")
endif ()

message(STATUS "basisu ${version} installed at "
        "${PREFIX}/bin/${eacp_models_basisu_name}")
