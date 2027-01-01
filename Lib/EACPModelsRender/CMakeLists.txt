add_library(eacp-models-render STATIC)

target_sources(eacp-models-render PRIVATE
        AdaptiveQuality.cpp
        AnimatedModel.cpp
        Analysis/ImageAnalysis.cpp
        Analysis/ImageComparison.cpp
        Bench/FrameBench.cpp
        Bench/FrameMonitor.cpp
        Capture/FixedStepClock.cpp
        Capture/Sequence.cpp
        Capture/Still.cpp
        Culling/InstanceCuller.cpp
        Deformation.cpp
        DeviceQuality.cpp
        DrawCulling.cpp
        Environment/AtmosphereBackground.cpp
        Environment/AtmosphereLighting.cpp
        Environment/CubePrefilter.cpp
        Environment/EnvironmentLighting.cpp
        Environment/KeyLight.cpp
        Environment/ReflectionProbe.cpp
        Environment/SkyRenderer.cpp
        EyeTilt.cpp
        FlyThroughCamera.cpp
        GBufferBinding.cpp
        GpuModel.cpp
        HeadLookCamera.cpp
        Input/HeadLookControls.cpp
        Input/OrbitControls.cpp
        Input/TouchNavigation.cpp
        MaterialMaps.cpp
        ModelImageView.cpp
        OrbitCamera.cpp
        PbrBinding.cpp
        PoseDeformation.cpp
        RenderResolution.cpp
        Renderer.cpp
        Shadows/ShadowRenderer.cpp
        Shadows/ShadowView.cpp
        SkeletonOverlay.cpp
        Skin/SkinLayers.cpp
        Tonemap.cpp
        Tracing/TracedScene.cpp
        Tracing/TracingSwitch.cpp
        Transmission/SceneColour.cpp
        Water/WaterRenderer.cpp
        Wind/SwayingMaterials.cpp)

target_include_directories(eacp-models-render PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# The renderer's instance transforms and tone curves are the blocks'.
target_link_libraries(eacp-models-render PUBLIC
        eacp-models eacp-models-blocks eacp-gpu)

set_default_target_setting(eacp-models-render)
add_ide_sources(eacp-models-render)
eacp_enable_unity_build(eacp-models-render)

# The shader tool reads the headers but cannot link this library, whose
# embedded blobs are the tool's output; it links the blocks, whose shading
# functions the renderer's shaders call.
eacp_add_precompiled_shaders(eacp-models-render
        SOURCES Shaders/ShaderSet.cpp
        LINK eacp-models eacp-models-blocks)

if (TARGET eacp-models-render-shaders)
    target_include_directories(eacp-models-render-shaders PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif ()
