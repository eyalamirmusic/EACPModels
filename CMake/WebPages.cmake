# eacp_models_web_single_page(<target>)
#
# On the web (Emscripten), adds <target>-page, not part of all, which writes
# <target>.html to EACP_MODELS_WEB_PAGES_DIRECTORY (default <build>/WebPages):
# eacp's own page for the app, <target>.html beside <target>.js, with the
# script inside it (WebPages/SinglePage.mjs, run with the toolchain's node).
# The script carries the wasm and whatever the app embeds, so the one file is
# the whole app, for any static host or a file:// URL. A Debug page is around
# 100 MB, a Release one 8 to 40. Needs EACP_WEB_SINGLE_FILE (eacp's default),
# and does nothing without it or off the web.
#
# The page opens on a loading screen (WebPages/LoadingScreen.html) over the
# app's still, <target>.jpg in EACP_MODELS_WEB_STILLS_DIRECTORY (default
# Assets/web/stills), or over a plain background when there is none.
#
# eacp_models_web_write_page_index(<title> [OMIT <text>])
#
# Adds web-pages, which builds every page eacp_models_web_single_page made so
# far, then writes index.html beside them (WebPages/PageIndex.mjs): a gallery
# with each page's download size, over the stills, which go to stills/ there.
# EACP_MODELS_WEB_GALLERY (default Assets/web/gallery.json) orders the cards
# and has their text. An app it leaves out comes last, under its DISPLAY_NAME
# and its DESCRIPTION without <text>.
#
# EACP_MODELS_WEB_SITE_URL is where the pages are published, for the index's
# link previews, which need absolute URLs.

set(EACP_MODELS_WEB_SITE_URL "https://eyalamirmusic.github.io/EACPModels/" CACHE STRING
        "Where the web pages are published")

set(EACP_MODELS_WEB_SINGLE_PAGE_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/WebPages/SinglePage.mjs")
set(EACP_MODELS_WEB_LOADING_SCREEN "${CMAKE_CURRENT_LIST_DIR}/WebPages/LoadingScreen.html")
set(EACP_MODELS_WEB_PAGE_INDEX_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/WebPages/PageIndex.mjs")
set(EACP_MODELS_WEB_PAGE_INDEX "${CMAKE_CURRENT_LIST_DIR}/WebPages/PageIndex.html")

if (NOT EACP_MODELS_WEB_PAGES_DIRECTORY)
    set(EACP_MODELS_WEB_PAGES_DIRECTORY "${PROJECT_BINARY_DIR}/WebPages")
endif ()

if (NOT EACP_MODELS_WEB_STILLS_DIRECTORY)
    set(EACP_MODELS_WEB_STILLS_DIRECTORY "${PROJECT_SOURCE_DIR}/Assets/web/stills")
endif ()

if (NOT EACP_MODELS_WEB_GALLERY)
    set(EACP_MODELS_WEB_GALLERY "${PROJECT_SOURCE_DIR}/Assets/web/gallery.json")
endif ()

function(eacp_models_web_single_page target)
    if (NOT EMSCRIPTEN OR NOT EACP_WEB_SINGLE_FILE)
        return()
    endif ()

    if (NOT CMAKE_CROSSCOMPILING_EMULATOR)
        message(FATAL_ERROR "eacp_models_web_single_page(${target}): no node "
                "(CMAKE_CROSSCOMPILING_EMULATOR) to write the page with")
    endif ()

    set(page "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.html")
    set(output "${EACP_MODELS_WEB_PAGES_DIRECTORY}/${target}.html")
    file(GLOB still CONFIGURE_DEPENDS
            "${EACP_MODELS_WEB_STILLS_DIRECTORY}/${target}.jpg")

    add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${EACP_MODELS_WEB_PAGES_DIRECTORY}"
            COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
            "${EACP_MODELS_WEB_SINGLE_PAGE_SCRIPT}"
            "${page}" "$<TARGET_FILE:${target}>" "${output}" ${still}
            DEPENDS ${target} "${page}" "${EACP_MODELS_WEB_SINGLE_PAGE_SCRIPT}"
            "${EACP_MODELS_WEB_LOADING_SCREEN}" ${still}
            COMMENT "Writing ${target} as one page"
            VERBATIM)

    add_custom_target(${target}-page DEPENDS "${output}")
    set_property(GLOBAL APPEND PROPERTY EACP_MODELS_WEB_PAGES ${target})
endfunction()

function(eacp_models_web_json_set json_var key text)
    string(REPLACE "\\" "\\\\" text "${text}")
    string(REPLACE "\"" "\\\"" text "${text}")
    string(JSON json SET "${${json_var}}" ${key} "\"${text}\"")
    set(${json_var} "${json}" PARENT_SCOPE)
endfunction()

function(eacp_models_web_write_page_index title)
    cmake_parse_arguments(PARSE_ARGV 1 INDEX "" "OMIT" "")
    get_property(apps GLOBAL PROPERTY EACP_MODELS_WEB_PAGES)

    if (NOT apps)
        return()
    endif ()

    set(site "{\"apps\": []}")
    eacp_models_web_json_set(site title "${title}")
    eacp_models_web_json_set(site url "${EACP_MODELS_WEB_SITE_URL}")

    set(position 0)
    set(pages "")
    set(stills "")

    foreach (app IN LISTS apps)
        get_target_property(name ${app} MACOSX_BUNDLE_BUNDLE_NAME)
        get_target_property(description ${app} EACP_APP_DESCRIPTION)

        if (NOT name)
            set(name "${app}")
        endif ()

        if (NOT description)
            set(description "")
        endif ()

        if (INDEX_OMIT)
            string(REPLACE "${INDEX_OMIT}" "" description "${description}")
            string(STRIP "${description}" description)
        endif ()

        set(entry "{}")
        eacp_models_web_json_set(entry app "${app}")
        eacp_models_web_json_set(entry name "${name}")
        eacp_models_web_json_set(entry description "${description}")
        string(JSON site SET "${site}" apps ${position} "${entry}")
        math(EXPR position "${position} + 1")

        file(GLOB still CONFIGURE_DEPENDS
                "${EACP_MODELS_WEB_STILLS_DIRECTORY}/${app}.jpg")
        list(APPEND stills ${still})
        list(APPEND pages "${EACP_MODELS_WEB_PAGES_DIRECTORY}/${app}.html")
    endforeach ()

    set(site_file "${CMAKE_CURRENT_BINARY_DIR}/WebPages.json")
    file(CONFIGURE OUTPUT "${site_file}" CONTENT "${site}\n" @ONLY)

    set(index "${EACP_MODELS_WEB_PAGES_DIRECTORY}/index.html")

    add_custom_command(OUTPUT "${index}"
            COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
            "${EACP_MODELS_WEB_PAGE_INDEX_SCRIPT}"
            "${site_file}" "${EACP_MODELS_WEB_GALLERY}"
            "${EACP_MODELS_WEB_STILLS_DIRECTORY}" "${EACP_MODELS_WEB_PAGES_DIRECTORY}"
            DEPENDS ${pages} ${stills} "${site_file}" "${EACP_MODELS_WEB_GALLERY}"
            "${EACP_MODELS_WEB_PAGE_INDEX_SCRIPT}" "${EACP_MODELS_WEB_PAGE_INDEX}"
            COMMENT "Writing the index of the web pages"
            VERBATIM)

    list(TRANSFORM apps APPEND -page OUTPUT_VARIABLE page_targets)
    add_custom_target(web-pages DEPENDS "${index}")
    add_dependencies(web-pages ${page_targets})
endfunction()
