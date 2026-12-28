add_library(eacp-models-ui STATIC)

target_sources(eacp-models-ui PRIVATE
        Capture.cpp
        CoverableOverlay.cpp
        FrameReadout.cpp
        LoadingScreen.cpp)

if (EMSCRIPTEN)
    target_sources(eacp-models-ui PRIVATE LoadingReport-Web.cpp)
else ()
    target_sources(eacp-models-ui PRIVATE LoadingReport.cpp)
endif ()

target_include_directories(eacp-models-ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(eacp-models-ui PUBLIC eacp-models-render)

# eacp builds its UI module where it has a glyph rasterizer. Without it the
# overlay keeps its interface and draws nothing (Overlay.h picks which).
if (EACP_HAS_TEXT)
    target_sources(eacp-models-ui PRIVATE
            LoadingPanel.cpp
            SettingsOverlay.cpp
            SettingsPanel.cpp)
    target_link_libraries(eacp-models-ui PUBLIC eacp-ui)
    target_compile_definitions(eacp-models-ui PUBLIC EACP_MODELS_HAS_SETTINGS_PANEL)
else ()
    target_sources(eacp-models-ui PRIVATE HiddenSettingsOverlay.cpp)
endif ()

set_default_target_setting(eacp-models-ui)
add_ide_sources(eacp-models-ui)
eacp_enable_unity_build(eacp-models-ui)
