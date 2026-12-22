add_library(eacp-models-blocks STATIC)

target_sources(eacp-models-blocks PRIVATE
        Bloom/Bloom.cpp
        Bloom/BloomChain.cpp
        Bloom/BloomComposite.cpp
        Bloom/BloomPrograms.cpp
        Blur/MotionBlur.cpp
        Blur/MotionBlurMaths.cpp
        Blur/MotionBlurPrograms.cpp
        Culling/Frustum.cpp
        Culling/ScreenFootprint.cpp
        Exposure/AutoExposure.cpp
        Exposure/ExposurePrograms.cpp
        Exposure/ExposureSettings.cpp
        GBuffer/DepthPriming.cpp
        GBuffer/DepthPrimingProgram.cpp
        GBuffer/GBufferTargets.cpp
        Grading/ColourGrading.cpp
        Instances/InstanceLists.cpp
        Instances/InstanceStreams.cpp
        Lens/Lens.cpp
        Lens/LensStreakProgram.cpp
        Mesh/GpuMesh.cpp
        Mesh/MeshVertices.cpp
        Particles/ParticleField.cpp
        Particles/ParticlePrograms.cpp
        Particles/Particles.cpp
        Present/ScaledTarget.cpp
        Present/UpscaleProgram.cpp
        Quality/DeviceLimits.cpp
        Quality/QualityGovernor.cpp
        Quality/ResolutionSetting.cpp
        Shading/Haze.cpp
        Shading/Parallax.cpp
        Shading/RainOnGlass.cpp
        Shading/Shading.cpp
        Shadows/CascadedShadowMap.cpp
        Shadows/CascadedShadowReceiver.cpp
        Shadows/LocalShadowReceivers.cpp
        Shadows/PointShadowMap.cpp
        Shadows/ShadowFitting.cpp
        Shadows/ShadowMap.cpp
        Shadows/ShadowReceiver.cpp
        Shadows/ShadowTargets.cpp
        Shadows/SpotShadowMaps.cpp
        Sky/GradientSkyProgram.cpp
        Temporal/TemporalAntialiasing.cpp
        Temporal/TemporalJitter.cpp
        Temporal/TemporalResolveProgram.cpp
        Temporal/TemporalSharpenProgram.cpp
        Temporal/TemporalUpscaling.cpp
        Textures/ImageTextures.cpp
        Textures/TextureArrays.cpp
        Trace/CameraRays.cpp
        Trace/GlobalIllumination.cpp
        Trace/HitShading.cpp
        Trace/RayQueryTraceKernels.cpp
        Trace/RayTracingTier.cpp
        Trace/SurfaceRays.cpp
        Trace/TraceComposite.cpp
        Trace/TraceDenoiser.cpp
        Trace/TracedLighting.cpp
        Trace/TraceLights.cpp
        Trace/TraceResolve.cpp
        Trace/TraceSampling.cpp
        Trace/TraceSurfaces.cpp
        Trace/Tracer.cpp
        Volumetrics/LightShafts.cpp
        Volumetrics/LightShaftPrograms.cpp
        Focus/DepthOfField.cpp
        Focus/DepthOfFieldPrograms.cpp
        Focus/FocusMaths.cpp
        Water/Water.cpp)

target_include_directories(eacp-models-blocks PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# The blocks stand apart from eacp-models-render: a game links these and
# its own shaders without the PBR renderer.
target_link_libraries(eacp-models-blocks PUBLIC eacp-models eacp-gpu)

set_default_target_setting(eacp-models-blocks)
add_ide_sources(eacp-models-blocks)
eacp_enable_unity_build(eacp-models-blocks)

# The shader tool cannot link this library, whose embedded blobs are its
# output, so it builds the shader-authoring sources (EDSL only, nothing that
# needs more than eacp-gpu and eacp-models) itself.
eacp_add_precompiled_shaders(eacp-models-blocks
        SOURCES
            Shaders/BlocksShaderSet.cpp
            Bloom/BloomComposite.cpp
            Bloom/BloomPrograms.cpp
            Blur/MotionBlurMaths.cpp
            Blur/MotionBlurPrograms.cpp
            Exposure/ExposurePrograms.cpp
            GBuffer/DepthPrimingProgram.cpp
            Lens/LensStreakProgram.cpp
            Particles/ParticlePrograms.cpp
            Present/UpscaleProgram.cpp
            Shading/Parallax.cpp
            Shading/RainOnGlass.cpp
            Shading/Shading.cpp
            Shadows/CascadedShadowReceiver.cpp
            Shadows/LocalShadowReceivers.cpp
            Shadows/ShadowReceiver.cpp
            Sky/GradientSkyProgram.cpp
            Temporal/TemporalResolveProgram.cpp
            Temporal/TemporalSharpenProgram.cpp
            Trace/CameraRays.cpp
            Trace/GlobalIllumination.cpp
            Trace/HitShading.cpp
            Trace/RayQueryTraceKernels.cpp
            Trace/SurfaceRays.cpp
            Trace/TraceComposite.cpp
            Trace/TraceDenoiser.cpp
            Trace/TraceLights.cpp
            Trace/TraceResolve.cpp
            Trace/TraceSampling.cpp
            Trace/TraceSurfaces.cpp
            Volumetrics/LightShaftPrograms.cpp
            Focus/DepthOfFieldPrograms.cpp
            Focus/FocusMaths.cpp
            Water/Water.cpp
        LINK eacp-models)

if (TARGET eacp-models-blocks-shaders)
    target_include_directories(eacp-models-blocks-shaders PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/..")
endif ()
