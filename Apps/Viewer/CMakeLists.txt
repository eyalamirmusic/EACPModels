eacp_add_app(Viewer Main.cpp
        BUNDLE_ID com.eacpmodels.viewer
        DISPLAY_NAME "Blender Model Viewer"
        DESCRIPTION "A GPU view that will show a model exported from Blender. ${EACP_MODELS_TOUCH_HINT}")

target_link_libraries(Viewer PRIVATE eacp-models-ui)
set_target_properties(Viewer PROPERTIES MACOSX_BUNDLE TRUE)
eacp_models_bundle_assets(Viewer
        DIRECTORY "${EACP_MODELS_ASSET_DIRECTORY}"
        FILES MultiMaterial.glb)

eacp_set_gui_subsystem(Viewer)
set_default_target_setting(Viewer)
eacp_enable_unity_build(Viewer)
