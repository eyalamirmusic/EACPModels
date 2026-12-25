eacp_add_app(MaterialShowcase
        Main.cpp
        BUNDLE_ID com.eacpmodels.materialshowcase
        DISPLAY_NAME "Material Showcase"
        DESCRIPTION "Spheres sweeping metallic, roughness and the KHR_materials_* extensions under image-based lighting. ${EACP_MODELS_TOUCH_HINT}")

target_link_libraries(MaterialShowcase PRIVATE eacp-models-ui)
set_target_properties(MaterialShowcase PROPERTIES MACOSX_BUNDLE TRUE)

eacp_set_gui_subsystem(MaterialShowcase)
set_default_target_setting(MaterialShowcase)
eacp_enable_unity_build(MaterialShowcase)
