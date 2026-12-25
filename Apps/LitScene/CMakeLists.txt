eacp_add_app(LitScene
        Main.cpp
        LitSceneView.cpp
        BUNDLE_ID com.eacpmodels.litscene
        DISPLAY_NAME "Lit Scene"
        DESCRIPTION "A room lit by punctual lights with shadows, and a camera fly-through. ${EACP_MODELS_TOUCH_HINT}")

target_link_libraries(LitScene PRIVATE eacp-models-ui)
set_target_properties(LitScene PROPERTIES MACOSX_BUNDLE TRUE)

# The room comes from the repository's own assets (Assets/LitRoom.glb), which
# the web build embeds in the page's file system and iOS and Android in the app.
if (IOS OR ANDROID)
    eacp_models_bundle_assets(LitScene
            DIRECTORY "${EACP_MODELS_ASSET_DIRECTORY}"
            FILES LitRoom.glb)
elseif (EMSCRIPTEN)
    target_link_options(LitScene PRIVATE
            "--embed-file=${PROJECT_SOURCE_DIR}/Assets/LitRoom.glb@/Assets/LitRoom.glb")
    set_property(TARGET LitScene APPEND PROPERTY
            LINK_DEPENDS "${PROJECT_SOURCE_DIR}/Assets/LitRoom.glb")
    target_compile_definitions(LitScene PRIVATE EACP_MODELS_OWN_ASSET_DIRECTORY="/Assets")
else ()
    target_compile_definitions(LitScene PRIVATE
            EACP_MODELS_OWN_ASSET_DIRECTORY="${PROJECT_SOURCE_DIR}/Assets")
endif ()

eacp_set_gui_subsystem(LitScene)
set_default_target_setting(LitScene)
eacp_enable_unity_build(LitScene)
