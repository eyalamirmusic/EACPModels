# blender_export_assets(<target>
#         SOURCES <file>...
#         [DIRECTORY <dir>]
#         [OUTPUT_DIR <dir>]
#         [DEPENDS <file>...]
#         [OPTIONS <argument>...]
#         [ENCODERS <tool>...]
#         [EMBED]
#         [FRESHNESS_TEST]
#         [OUTPUT_VARIABLE <var>])
#
# Exports each source to <name>.glb at build time through a headless Blender
# and Tools/blender/export_gltf.py, where Blender is found, and otherwise uses
# the committed <name>.glb in OUTPUT_DIR, so a build never needs Blender. A
# source is a .blend, or a .py generator script that builds its scene with
# bpy in Blender's empty scene (any arguments after `--` are the exporter's).
#
# Relative SOURCES and DEPENDS are found in DIRECTORY, else the calling
# directory. DEPENDS are other files an export reads (modules a generator
# imports, textures a .blend links); OPTIONS go to export_gltf.py
# (--selected-only). The export runs again only when a source, a dependency,
# the export script or the options change, and Blender runs only when neither
# the build tree's .glb nor the committed one records what an export would
# record now (asset.extras.eacpProvenance); the build tree's copy is then
# written back over the committed one, ready to commit.
#
# ENCODERS names the tools a generator runs besides Blender; the one known is
# basisu, Basis Universal's encoder at the release CMake/Basisu.cmake pins,
# found by blender_find_basisu and handed to the generator as
# EACP_MODELS_BASISU. The provenance records each as "<tool> <version>", so
# moving to another release makes the export stale. Where an encoder is not
# found the committed .glb is used, as where Blender is not.
#
# EMBED embeds the .glb files in <target> on every platform, read back with
# EACPModels::bundledAssetBytes(<name>.glb) or bundledAssetFile.
# OUTPUT_VARIABLE receives the paths of the .glb files the build uses. Each
# committed .glb (one with an OUTPUT_DIR) is recorded on <target> for
# blender_add_export_freshness_tests. FRESHNESS_TEST, kept for existing
# callers, registers those tests at once, in the calling directory.
#
# blender_add_export_freshness_tests(<target> [CHECK_EXPORTER])
#
# Registers, in the calling directory, blender_add_asset_freshness_test's
# BlenderAssetFreshness.<target>.<name> for each committed .glb that
# blender_export_assets(<target> ...) calls so far have recorded and not yet
# registered. Call it where the project defines its tests (after
# enable_testing(), under its own tests option), so a library that exports
# its assets in its own CMakeLists adds no tests to the projects using it.
#
# Blender is found as EACPModels::findBlender finds it: the
# BLENDER_EXECUTABLE cache variable, else the EACP_MODELS_BLENDER
# environment variable (either may name a Blender.app), else `blender` on
# PATH, else the installers' locations. A path named but missing is not
# found: the build uses the committed files rather than another Blender. -DEACP_MODELS_EXPORT_ASSETS=OFF uses the
# committed files even where Blender is found.
#
# blender_add_asset_freshness_test(NAME <test> ASSET <glb> SOURCE <file>
#         [DEPENDS <file>...] [OPTIONS <argument>...] [ENCODERS <tool>...]
#         [CHECK_EXPORTER] [EXPORT_SCRIPT <file>])
#
# A test, needing no Blender, that fails when the committed ASSET does not
# record SOURCE's hash, DEPENDS' hashes, OPTIONS and the pinned versions of
# ENCODERS. CHECK_EXPORTER also fails
# it when the export script (EXPORT_SCRIPT, else this library's) has changed
# since; it is off by default so that updating this library does not fail a
# project's tests before its assets are exported again.

option(EACP_MODELS_EXPORT_ASSETS
        "Export Blender sources at build time where Blender is found" ON)

# The basisu to encode with, or empty: the BASISU_EXECUTABLE cache variable,
# else the EACP_MODELS_BASISU environment variable, else where
# Tools/basisu/BuildBasisu.cmake installs it, else `basisu` on PATH. One that
# reports another version than EACP_MODELS_BASISU_VERSION is not found.
function(blender_find_basisu out_var)
    # Here rather than beside the functions: a function sees its caller's
    # variables, and callers live in other directories.
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Basisu.cmake")
    set(${out_var} "" PARENT_SCOPE)

    if (BASISU_EXECUTABLE)
        set(basisu "${BASISU_EXECUTABLE}")
    elseif (NOT "$ENV{EACP_MODELS_BASISU}" STREQUAL "")
        set(basisu "$ENV{EACP_MODELS_BASISU}")
    elseif (EXISTS "${EACP_MODELS_BASISU_DEFAULT_LOCATION}")
        set(basisu "${EACP_MODELS_BASISU_DEFAULT_LOCATION}")
    else ()
        find_program(EACP_MODELS_FOUND_BASISU NAMES basisu
                DOC "Basis Universal's encoder, found on PATH")
        mark_as_advanced(EACP_MODELS_FOUND_BASISU)
        set(basisu "${EACP_MODELS_FOUND_BASISU}")
    endif ()

    get_property(reported GLOBAL PROPERTY _BLENDER_BASISU_REPORTED)
    set_property(GLOBAL PROPERTY _BLENDER_BASISU_REPORTED TRUE)

    if (NOT basisu OR NOT EXISTS "${basisu}" OR IS_DIRECTORY "${basisu}")
        if (NOT reported)
            message(STATUS "basisu not found (cmake -P "
                    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Tools/basisu/"
                    "BuildBasisu.cmake builds it): using the committed exports "
                    "that need it")
        endif ()

        return()
    endif ()

    eacp_models_basisu_version(version "${basisu}")

    if (NOT version STREQUAL EACP_MODELS_BASISU_VERSION)
        if (NOT reported)
            message(STATUS "${basisu} is basisu '${version}', not "
                    "${EACP_MODELS_BASISU_VERSION}: using the committed exports "
                    "that need it")
        endif ()

        return()
    endif ()

    if (NOT reported)
        message(STATUS "Encoding KTX2 textures with basisu ${version} at ${basisu}")
    endif ()

    set(${out_var} "${basisu}" PARENT_SCOPE)
endfunction()

# "<tool> <version>" for each of ENCODERS, at the versions this project pins.
function(_blender_encoder_versions out_var context)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Basisu.cmake")
    set(versions "")

    foreach (encoder IN LISTS ARGN)
        if (encoder STREQUAL "basisu")
            list(APPEND versions "basisu ${EACP_MODELS_BASISU_VERSION}")
        else ()
            message(FATAL_ERROR "${context}: unknown encoder ${encoder} (the one "
                    "known is basisu)")
        endif ()
    endforeach ()

    set(${out_var} "${versions}" PARENT_SCOPE)
endfunction()

function(_blender_executable_inside out_var path)
    if (path MATCHES "\\.app/?$" AND IS_DIRECTORY "${path}")
        set(path "${path}/Contents/MacOS/Blender")
    endif ()

    set(${out_var} "${path}" PARENT_SCOPE)
endfunction()

function(_blender_standard_locations out_var)
    set(locations "")

    if (CMAKE_HOST_APPLE)
        foreach (applications "/Applications" "$ENV{HOME}/Applications")
            list(APPEND locations "${applications}/Blender.app/Contents/MacOS")
            file(GLOB versioned LIST_DIRECTORIES true "${applications}/Blender*.app")
            list(SORT versioned COMPARE NATURAL ORDER DESCENDING)

            foreach (install IN LISTS versioned)
                list(APPEND locations "${install}/Contents/MacOS")
            endforeach ()
        endforeach ()
    elseif (CMAKE_HOST_WIN32)
        set(program_files "$ENV{ProgramFiles}")

        if (program_files STREQUAL "")
            set(program_files "C:/Program Files")
        endif ()

        file(TO_CMAKE_PATH "${program_files}" program_files)
        file(GLOB versioned LIST_DIRECTORIES true
                "${program_files}/Blender Foundation/Blender*")
        list(SORT versioned COMPARE NATURAL ORDER DESCENDING)
        list(APPEND locations ${versioned}
                "C:/Program Files (x86)/Steam/steamapps/common/Blender")
    else ()
        file(GLOB versioned LIST_DIRECTORIES true "/opt/blender*")
        list(SORT versioned COMPARE NATURAL ORDER DESCENDING)
        list(APPEND locations /usr/bin /usr/local/bin /snap/bin
                "$ENV{HOME}/.local/share/flatpak/exports/bin"
                /var/lib/flatpak/exports/bin ${versioned})
    endif ()

    set(${out_var} "${locations}" PARENT_SCOPE)
endfunction()

# The Blender to export with, or empty when there is none or exporting is off.
function(blender_find_executable out_var)
    set(${out_var} "" PARENT_SCOPE)

    if (NOT EACP_MODELS_EXPORT_ASSETS)
        return()
    endif ()

    # The same order as EACPModels::findBlender: a path that is named but
    # missing is not found, and never falls through to another Blender.
    set(named "")

    if (BLENDER_EXECUTABLE)
        set(named "${BLENDER_EXECUTABLE}")
        set(named_by "BLENDER_EXECUTABLE")
    elseif (NOT "$ENV{EACP_MODELS_BLENDER}" STREQUAL "")
        set(named "$ENV{EACP_MODELS_BLENDER}")
        set(named_by "the EACP_MODELS_BLENDER environment variable")
    else ()
        _blender_standard_locations(locations)
        find_program(EACP_MODELS_FOUND_BLENDER
                NAMES blender Blender org.blender.Blender
                PATHS ${locations}
                NO_PACKAGE_ROOT_PATH
                NO_CMAKE_PATH
                NO_CMAKE_ENVIRONMENT_PATH
                NO_CMAKE_SYSTEM_PATH
                NO_CMAKE_FIND_ROOT_PATH
                DOC "The Blender found on PATH or where the installers put it")
        mark_as_advanced(EACP_MODELS_FOUND_BLENDER)
        set(blender "${EACP_MODELS_FOUND_BLENDER}")
    endif ()

    if (named)
        _blender_executable_inside(blender "${named}")
    endif ()

    get_property(reported GLOBAL PROPERTY _BLENDER_EXPORT_REPORTED)

    if (blender AND EXISTS "${blender}" AND NOT IS_DIRECTORY "${blender}")
        if (NOT reported)
            message(STATUS "Exporting Blender assets with ${blender}")
        endif ()

        set(${out_var} "${blender}" PARENT_SCOPE)
    elseif (NOT reported AND named)
        message(STATUS "Blender not found at ${named} (from ${named_by}): using "
                "the committed Blender exports")
    elseif (NOT reported)
        message(STATUS "Blender not found: using the committed Blender exports")
    endif ()

    set_property(GLOBAL PROPERTY _BLENDER_EXPORT_REPORTED TRUE)
endfunction()

function(_blender_write_recipe file)
    set(content "")

    foreach (variable IN LISTS ARGN)
        string(APPEND content "set(${variable} [==[${${variable}}]==])\n")
    endforeach ()

    file(CONFIGURE OUTPUT "${file}" CONTENT "${content}" @ONLY)
endfunction()

function(blender_add_asset_freshness_test)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "CHECK_EXPORTER"
            "NAME;ASSET;SOURCE;EXPORT_SCRIPT" "DEPENDS;OPTIONS;ENCODERS")

    if (NOT ARG_NAME OR NOT ARG_ASSET OR NOT ARG_SOURCE)
        message(FATAL_ERROR
                "blender_add_asset_freshness_test needs NAME, ASSET and SOURCE")
    endif ()

    set(tools "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BlenderExport")
    set(ASSET "${ARG_ASSET}")
    set(ASSET_SOURCE "${ARG_SOURCE}")
    set(ASSET_DEPENDS "")
    set(ASSET_OPTIONS "${ARG_OPTIONS}")
    _blender_encoder_versions(ASSET_ENCODERS "blender_add_asset_freshness_test"
            ${ARG_ENCODERS})
    set(EXPORT_SCRIPT "")

    cmake_path(ABSOLUTE_PATH ASSET NORMALIZE)
    cmake_path(ABSOLUTE_PATH ASSET_SOURCE NORMALIZE)

    foreach (dependency IN LISTS ARG_DEPENDS)
        cmake_path(ABSOLUTE_PATH dependency NORMALIZE)
        list(APPEND ASSET_DEPENDS "${dependency}")
    endforeach ()

    if (ARG_CHECK_EXPORTER)
        set(EXPORT_SCRIPT "${ARG_EXPORT_SCRIPT}")

        if (NOT EXPORT_SCRIPT)
            set(EXPORT_SCRIPT
                    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Tools/blender/export_gltf.py")
        endif ()

        cmake_path(ABSOLUTE_PATH EXPORT_SCRIPT NORMALIZE)
    endif ()

    string(MAKE_C_IDENTIFIER "${ARG_NAME}" recipe_name)
    set(recipe "${CMAKE_CURRENT_BINARY_DIR}/BlenderFreshness/${recipe_name}.cmake")
    _blender_write_recipe("${recipe}"
            ASSET ASSET_SOURCE ASSET_DEPENDS ASSET_OPTIONS ASSET_ENCODERS
            EXPORT_SCRIPT)

    add_test(NAME ${ARG_NAME}
            COMMAND "${CMAKE_COMMAND}" "-DRECIPE=${recipe}"
                -P "${tools}/CheckAssetFreshness.cmake")
endfunction()

function(_blender_record_freshness_entry target stem asset source depends options
        encoders)
    get_property(stems TARGET ${target} PROPERTY _BLENDER_FRESHNESS_STEMS)

    if (stem IN_LIST stems)
        message(FATAL_ERROR "blender_export_assets(${target}): two calls export "
                "to ${stem}.glb")
    endif ()

    string(MAKE_C_IDENTIFIER "${stem}" key)
    set_property(TARGET ${target} APPEND PROPERTY _BLENDER_FRESHNESS_STEMS "${stem}")
    set_property(TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_ASSET "${asset}")
    set_property(TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_SOURCE "${source}")
    set_property(TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_DEPENDS "${depends}")
    set_property(TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_OPTIONS "${options}")
    set_property(TARGET ${target}
            PROPERTY _BLENDER_FRESHNESS_${key}_ENCODERS "${encoders}")
endfunction()

function(_blender_register_freshness_entries target stems check_exporter)
    set(exporter_check "")

    if (check_exporter)
        set(exporter_check CHECK_EXPORTER)
    endif ()

    foreach (stem IN LISTS stems)
        string(MAKE_C_IDENTIFIER "${stem}" key)
        get_property(registered TARGET ${target}
                PROPERTY _BLENDER_FRESHNESS_${key}_REGISTERED)

        if (registered)
            continue()
        endif ()

        get_property(asset TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_ASSET)
        get_property(source TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_SOURCE)
        get_property(depends TARGET ${target}
                PROPERTY _BLENDER_FRESHNESS_${key}_DEPENDS)
        get_property(options TARGET ${target}
                PROPERTY _BLENDER_FRESHNESS_${key}_OPTIONS)
        get_property(encoders TARGET ${target}
                PROPERTY _BLENDER_FRESHNESS_${key}_ENCODERS)

        blender_add_asset_freshness_test(
                NAME BlenderAssetFreshness.${target}.${stem}
                ASSET "${asset}"
                SOURCE "${source}"
                DEPENDS ${depends}
                OPTIONS ${options}
                ENCODERS ${encoders}
                ${exporter_check})
        set_property(TARGET ${target} PROPERTY _BLENDER_FRESHNESS_${key}_REGISTERED TRUE)
    endforeach ()
endfunction()

function(blender_add_export_freshness_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "CHECK_EXPORTER" "" "")

    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "blender_add_export_freshness_tests(${target}): "
                "unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif ()

    if (NOT TARGET ${target})
        message(FATAL_ERROR
                "blender_add_export_freshness_tests: no target named ${target}")
    endif ()

    get_property(stems TARGET ${target} PROPERTY _BLENDER_FRESHNESS_STEMS)

    if (NOT stems)
        message(FATAL_ERROR "blender_add_export_freshness_tests(${target}): no "
                "blender_export_assets(${target} ...) call with an OUTPUT_DIR "
                "comes before it")
    endif ()

    _blender_register_freshness_entries(${target} "${stems}" "${ARG_CHECK_EXPORTER}")
endfunction()

function(blender_export_assets target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "EMBED;FRESHNESS_TEST"
            "DIRECTORY;OUTPUT_DIR;OUTPUT_VARIABLE"
            "SOURCES;DEPENDS;OPTIONS;ENCODERS")

    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "blender_export_assets(${target}): unknown arguments "
                "${ARG_UNPARSED_ARGUMENTS}")
    endif ()

    if (NOT ARG_SOURCES)
        message(FATAL_ERROR "blender_export_assets(${target}) needs SOURCES")
    endif ()

    if (NOT ARG_DIRECTORY)
        set(ARG_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif ()

    cmake_path(ABSOLUTE_PATH ARG_DIRECTORY NORMALIZE)

    if (ARG_OUTPUT_DIR)
        cmake_path(ABSOLUTE_PATH ARG_OUTPUT_DIR NORMALIZE)
    elseif (ARG_FRESHNESS_TEST)
        message(FATAL_ERROR
                "blender_export_assets(${target}): FRESHNESS_TEST needs OUTPUT_DIR")
    endif ()

    set(tools "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BlenderExport")
    set(EXPORT_SCRIPT "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Tools/blender/export_gltf.py")
    cmake_path(NORMAL_PATH EXPORT_SCRIPT)

    get_property(call TARGET ${target} PROPERTY _BLENDER_EXPORT_CALLS)

    if (NOT call)
        set(call 0)
    endif ()

    math(EXPR next_call "${call} + 1")
    set_property(TARGET ${target} PROPERTY _BLENDER_EXPORT_CALLS ${next_call})
    set(build_directory "${CMAKE_CURRENT_BINARY_DIR}/BlenderExports/${target}")

    set(ASSET_DEPENDS "")

    foreach (dependency IN LISTS ARG_DEPENDS)
        cmake_path(ABSOLUTE_PATH dependency BASE_DIRECTORY "${ARG_DIRECTORY}"
                NORMALIZE)
        list(APPEND ASSET_DEPENDS "${dependency}")
    endforeach ()

    set(ASSET_OPTIONS "${ARG_OPTIONS}")
    _blender_encoder_versions(ASSET_ENCODERS "blender_export_assets(${target})"
            ${ARG_ENCODERS})
    blender_find_executable(blender)
    set(BLENDER_EXECUTABLE "${blender}")
    set(BASISU_EXECUTABLE "")

    if (BLENDER_EXECUTABLE AND "basisu" IN_LIST ARG_ENCODERS)
        blender_find_basisu(BASISU_EXECUTABLE)

        if (NOT BASISU_EXECUTABLE)
            set(BLENDER_EXECUTABLE "")
        endif ()
    endif ()

    set(glb_files "")
    set(exported_files "")
    set(names "")

    foreach (ASSET_SOURCE IN LISTS ARG_SOURCES)
        cmake_path(ABSOLUTE_PATH ASSET_SOURCE BASE_DIRECTORY "${ARG_DIRECTORY}"
                NORMALIZE)
        cmake_path(GET ASSET_SOURCE STEM LAST_ONLY stem)
        cmake_path(GET ASSET_SOURCE EXTENSION LAST_ONLY extension)
        string(TOLOWER "${extension}" extension)

        if (NOT extension STREQUAL ".blend" AND NOT extension STREQUAL ".py")
            message(FATAL_ERROR "blender_export_assets(${target}): ${ASSET_SOURCE} "
                    "is neither a .blend nor a .py generator script")
        endif ()

        if (stem IN_LIST names)
            message(FATAL_ERROR "blender_export_assets(${target}): two sources "
                    "export to ${stem}.glb")
        endif ()

        list(APPEND names "${stem}")
        set(ASSET_COMMITTED "")

        if (ARG_OUTPUT_DIR)
            set(ASSET_COMMITTED "${ARG_OUTPUT_DIR}/${stem}.glb")
        endif ()

        if (BLENDER_EXECUTABLE)
            set(ASSET_OUTPUT "${build_directory}/${stem}.glb")
            set(recipe "${build_directory}/${stem}.recipe.cmake")
            _blender_write_recipe("${recipe}"
                    BLENDER_EXECUTABLE ASSET_SOURCE ASSET_DEPENDS ASSET_OPTIONS
                    ASSET_ENCODERS BASISU_EXECUTABLE EXPORT_SCRIPT ASSET_OUTPUT
                    ASSET_COMMITTED)

            add_custom_command(OUTPUT "${ASSET_OUTPUT}"
                    COMMAND "${CMAKE_COMMAND}" "-DRECIPE=${recipe}"
                        -P "${tools}/ExportAsset.cmake"
                    DEPENDS "${ASSET_SOURCE}" ${ASSET_DEPENDS} "${EXPORT_SCRIPT}"
                        "${recipe}" "${tools}/ExportAsset.cmake"
                        "${tools}/AssetProvenance.cmake"
                        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Basisu.cmake"
                    COMMENT "Exporting ${stem}.glb with Blender"
                    VERBATIM)

            list(APPEND glb_files "${ASSET_OUTPUT}")
            list(APPEND exported_files "${ASSET_OUTPUT}")
        elseif (ASSET_COMMITTED AND EXISTS "${ASSET_COMMITTED}")
            list(APPEND glb_files "${ASSET_COMMITTED}")
        else ()
            message(FATAL_ERROR "blender_export_assets(${target}): no Blender to "
                    "export ${ASSET_SOURCE}, and no committed ${stem}.glb in "
                    "OUTPUT_DIR (${ARG_OUTPUT_DIR}). Install Blender or set "
                    "BLENDER_EXECUTABLE.")
        endif ()

        if (ASSET_COMMITTED)
            _blender_record_freshness_entry(${target} "${stem}" "${ASSET_COMMITTED}"
                    "${ASSET_SOURCE}" "${ASSET_DEPENDS}" "${ASSET_OPTIONS}"
                    "${ARG_ENCODERS}")
        endif ()
    endforeach ()

    if (ARG_FRESHNESS_TEST)
        _blender_register_freshness_entries(${target} "${names}" FALSE)
    endif ()

    if (exported_files)
        set(export_target ${target}_BlenderExports${call})
        add_custom_target(${export_target} DEPENDS ${exported_files})
        add_dependencies(${target} ${export_target})
    endif ()

    if (ARG_EMBED)
        res_embed_add(${target}
                FILES ${glb_files}
                NAMESPACE BlenderExportedAssets${call}
                CATEGORY EACPModelsBundledAssets)
    endif ()

    if (ARG_OUTPUT_VARIABLE)
        set(${ARG_OUTPUT_VARIABLE} "${glb_files}" PARENT_SCOPE)
    endif ()
endfunction()
