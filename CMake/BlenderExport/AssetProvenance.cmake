# How blender_export_assets hashes its inputs and reads what a .glb records,
# shared by the export step (ExportAsset.cmake) and the freshness check
# (CheckAssetFreshness.cmake), which both run with cmake -P. The C++ side,
# readAssetProvenance and computeAssetSourceSha256, is
# Lib/EACPModels/Files/AssetProvenance.cpp: keep the two in step.

set(blender_provenance_format_version 1)

# Text sources hash with CRLF read as LF, so a Windows checkout hashes as the
# commit does; anything else hashes as its bytes.
function(blender_is_text_asset_source out_var file)
    cmake_path(GET file EXTENSION LAST_ONLY extension)
    string(TOLOWER "${extension}" extension)
    set(text_extensions .py .txt .json .c .cc .cpp .h .hpp .cmake)

    if (extension IN_LIST text_extensions)
        set(${out_var} TRUE PARENT_SCOPE)
    else ()
        set(${out_var} FALSE PARENT_SCOPE)
    endif ()
endfunction()

function(blender_hash_asset_source out_var file)
    blender_is_text_asset_source(is_text "${file}")

    if (is_text)
        file(READ "${file}" text)
        string(REPLACE "\r\n" "\n" text "${text}")
        string(SHA256 hash "${text}")
    else ()
        file(SHA256 "${file}" hash)
    endif ()

    set(${out_var} "${hash}" PARENT_SCOPE)
endfunction()

# One line per file, "<name> <hash>", hashed together; empty for none.
function(blender_hash_asset_dependencies out_var)
    set(lines "")

    foreach (file IN LISTS ARGN)
        blender_hash_asset_source(hash "${file}")
        cmake_path(GET file FILENAME name)
        string(APPEND lines "${name} ${hash}\n")
    endforeach ()

    if (lines STREQUAL "")
        set(${out_var} "" PARENT_SCOPE)
    else ()
        string(SHA256 hash "${lines}")
        set(${out_var} "${hash}" PARENT_SCOPE)
    endif ()
endfunction()

function(blender_json_quote out_var text)
    string(REPLACE "\\" "\\\\" text "${text}")
    string(REPLACE "\"" "\\\"" text "${text}")
    set(${out_var} "\"${text}\"" PARENT_SCOPE)
endfunction()

# The provenance an export of SOURCE would record now. EXPORT_SCRIPT is left
# out of it when not given, for checks that ignore the exporter. ENCODERS,
# "<tool> <version>" each, are the encoders the export runs besides Blender
# (blender_export_assets' ENCODERS), recorded only when there are some.
function(blender_expected_provenance out_var)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "SOURCE;EXPORT_SCRIPT"
            "DEPENDS;OPTIONS;ENCODERS")

    cmake_path(GET ARG_SOURCE FILENAME source_name)
    cmake_path(GET ARG_SOURCE EXTENSION LAST_ONLY extension)
    string(TOLOWER "${extension}" extension)

    if (extension STREQUAL ".py")
        set(kind generator)
    else ()
        set(kind blend)
    endif ()

    blender_hash_asset_source(source_hash "${ARG_SOURCE}")
    blender_hash_asset_dependencies(dependencies_hash ${ARG_DEPENDS})

    set(json "{}")
    string(JSON json SET "${json}" formatVersion
            "${blender_provenance_format_version}")
    blender_json_quote(value "${source_name}")
    string(JSON json SET "${json}" source "${value}")
    string(JSON json SET "${json}" sourceKind "\"${kind}\"")
    string(JSON json SET "${json}" sourceSha256 "\"${source_hash}\"")
    string(JSON json SET "${json}" dependenciesSha256 "\"${dependencies_hash}\"")

    if (ARG_EXPORT_SCRIPT)
        blender_hash_asset_source(script_hash "${ARG_EXPORT_SCRIPT}")
        string(JSON json SET "${json}" exportScriptSha256 "\"${script_hash}\"")
    endif ()

    _blender_json_set_strings(json "${json}" options ${ARG_OPTIONS})

    if (ARG_ENCODERS)
        _blender_json_set_strings(json "${json}" encoders ${ARG_ENCODERS})
    endif ()

    set(${out_var} "${json}" PARENT_SCOPE)
endfunction()

# JSON with MEMBER set to an array of the remaining arguments as strings.
function(_blender_json_set_strings out_var json member)
    string(JSON json SET "${json}" ${member} "[]")
    set(index 0)

    foreach (text IN LISTS ARGN)
        blender_json_quote(value "${text}")
        string(JSON json SET "${json}" ${member} ${index} "${value}")
        math(EXPR index "${index} + 1")
    endforeach ()

    set(${out_var} "${json}" PARENT_SCOPE)
endfunction()

# asset.extras.eacpProvenance of a .glb as JSON text; empty when the file is
# missing, is no .glb or records none.
function(blender_read_recorded_provenance out_var glb)
    set(${out_var} "" PARENT_SCOPE)

    if (NOT EXISTS "${glb}" OR IS_DIRECTORY "${glb}")
        return()
    endif ()

    file(READ "${glb}" header HEX LIMIT 20)
    string(LENGTH "${header}" header_length)

    if (NOT header_length EQUAL 40 OR NOT header MATCHES "^676c5446")
        return()
    endif ()

    # The JSON chunk's length, a little-endian word at byte 12, and its type.
    string(SUBSTRING "${header}" 24 2 byte0)
    string(SUBSTRING "${header}" 26 2 byte1)
    string(SUBSTRING "${header}" 28 2 byte2)
    string(SUBSTRING "${header}" 30 2 byte3)
    string(SUBSTRING "${header}" 32 8 chunk_type)

    if (NOT chunk_type STREQUAL "4a534f4e")
        return()
    endif ()

    math(EXPR json_length "0x${byte3}${byte2}${byte1}${byte0}")
    file(READ "${glb}" document OFFSET 20 LIMIT ${json_length})
    string(JSON recorded ERROR_VARIABLE error
            GET "${document}" asset extras eacpProvenance)

    if (error)
        return()
    endif ()

    set(${out_var} "${recorded}" PARENT_SCOPE)
endfunction()

function(_blender_json_member out_var json member)
    string(JSON value ERROR_VARIABLE error GET "${json}" ${member})

    if (error)
        set(value "<none>")
    endif ()

    set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(_blender_json_strings out_var json member)
    string(JSON count ERROR_VARIABLE error LENGTH "${json}" ${member})

    if (error)
        set(${out_var} "<none>" PARENT_SCOPE)
        return()
    endif ()

    set(strings "")

    if (count GREATER 0)
        math(EXPR last "${count} - 1")

        foreach (index RANGE ${last})
            string(JSON text GET "${json}" ${member} ${index})
            list(APPEND strings "${text}")
        endforeach ()
    endif ()

    set(${out_var} "${strings}" PARENT_SCOPE)
endfunction()

# The names of the fields where RECORDED is not what EXPECTED says, among
# the format, the hashes in EXPECTED, the options and the encoders.
function(blender_provenance_differences out_var expected recorded)
    set(fields formatVersion sourceSha256 dependenciesSha256)
    string(JSON script_hash ERROR_VARIABLE no_script
            GET "${expected}" exportScriptSha256)

    if (NOT no_script)
        list(APPEND fields exportScriptSha256)
    endif ()

    set(differences "")

    foreach (field IN LISTS fields)
        _blender_json_member(want "${expected}" ${field})
        _blender_json_member(have "${recorded}" ${field})

        if (NOT want STREQUAL have)
            list(APPEND differences ${field})
        endif ()
    endforeach ()

    foreach (member options encoders)
        _blender_json_strings(want "${expected}" ${member})
        _blender_json_strings(have "${recorded}" ${member})

        if (NOT want STREQUAL have)
            list(APPEND differences ${member})
        endif ()
    endforeach ()

    set(${out_var} "${differences}" PARENT_SCOPE)
endfunction()
