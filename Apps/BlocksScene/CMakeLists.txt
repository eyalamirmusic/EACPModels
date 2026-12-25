eacp_add_app(BlocksScene
        Main.cpp
        BlocksSceneView.cpp
        SceneSurfaceProgram.cpp
        BUNDLE_ID com.eacpmodels.blocksscene
        DISPLAY_NAME "Blocks Scene"
        DESCRIPTION "A scene assembled from eacp-models-blocks: instanced meshes, a shadow map or cascaded shadows, stylised lighting, haze and a gradient sky.")

target_link_libraries(BlocksScene PRIVATE eacp-models-blocks)

# The scene draws with the blocks alone. The Settings button and --still come
# from the demos' shared controls, which are built with the PBR renderer;
# without them U still changes the resolution.
if (TARGET eacp-models-ui)
    target_link_libraries(BlocksScene PRIVATE eacp-models-ui)
    target_compile_definitions(BlocksScene PRIVATE
            BLOCKS_SCENE_HAS_SETTINGS_OVERLAY)
endif ()

set_target_properties(BlocksScene PROPERTIES MACOSX_BUNDLE TRUE)

eacp_set_gui_subsystem(BlocksScene)
set_default_target_setting(BlocksScene)
eacp_enable_unity_build(BlocksScene)

# The app's own program, composed from the blocks' functions, compiled at
# build time as a game's would be; the tool links the blocks library for them.
eacp_add_precompiled_shaders(BlocksScene
        SOURCES
            SceneShaderSet.cpp
            SceneSurfaceProgram.cpp
        LINK eacp-models-blocks)
