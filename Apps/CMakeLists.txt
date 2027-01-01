set(CMAKE_FOLDER Examples)

include(WebPages)

# iOS, Android and the web start an app with no path to a file and no source
# tree beside it, so there a demo carries its default model inside itself
# (eacp_models_bundle_assets), read back with EACPModels::bundledAssetFile.
set(EACP_MODELS_ASSET_DIRECTORY "${PROJECT_SOURCE_DIR}/Assets")

set(apps BlocksScene)

# These draw through the PBR renderer, which EACP_MODELS_BUILD_RENDER can
# leave out.
if (TARGET eacp-models-render)
    list(APPEND apps AnimatedCharacter ClockworkWorkshop Conservatory Human LitScene
            MaterialShowcase Overclock Raceway RallyCockpit SunkenTemple Vault Viewer)
endif ()

set(EACP_MODELS_TOUCH_HINT "On a touch screen, drag two fingers up or down to move forward and back, and pinch to zoom.")

# Human's camera stays with the person, so there is no moving forward and back.
set(EACP_MODELS_HUMAN_TOUCH_HINT "On a touch screen, drag one finger to look from another side, and pinch to zoom.")

# On the web web-pages writes each demo as one self-contained page, with a
# gallery of them all, index.html, to <build>/WebPages.
foreach (app IN LISTS apps)
    add_subdirectory(${app})
    eacp_models_web_single_page(${app})
endforeach ()

# OMIT takes one text. Human's own page is configured by now and keeps the hint.
if (TARGET Human)
    get_target_property(human_text Human EACP_APP_DESCRIPTION)
    string(REPLACE "${EACP_MODELS_HUMAN_TOUCH_HINT}" "" human_text "${human_text}")
    set_target_properties(Human PROPERTIES EACP_APP_DESCRIPTION "${human_text}")
endif ()

eacp_models_web_write_page_index("EACPModels" OMIT "${EACP_MODELS_TOUCH_HINT}")
