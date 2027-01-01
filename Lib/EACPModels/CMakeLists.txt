include(ImportDependencies)

# Compile third-party sources separately from the project's C++ settings.
add_library(eacp-models-import-dependencies OBJECT
        Import/Cgltf.c
        "${mikktspace_SOURCE_DIR}/mikktspace.c"
        "${meshoptimizer_SOURCE_DIR}/src/allocator.cpp"
        "${meshoptimizer_SOURCE_DIR}/src/indexcodec.cpp"
        "${meshoptimizer_SOURCE_DIR}/src/simplifier.cpp"
        "${meshoptimizer_SOURCE_DIR}/src/vertexcodec.cpp"
        "${meshoptimizer_SOURCE_DIR}/src/vertexfilter.cpp"
        "${basis_universal_SOURCE_DIR}/transcoder/basisu_transcoder.cpp"
        "${basis_universal_SOURCE_DIR}/zstd/zstddeclib.c"
        Textures/Bcdec.c)

target_include_directories(eacp-models-import-dependencies SYSTEM PUBLIC
        "${cgltf_SOURCE_DIR}"
        "${mikktspace_SOURCE_DIR}"
        "${meshoptimizer_SOURCE_DIR}/src"
        "${stb_SOURCE_DIR}"
        "${basis_universal_SOURCE_DIR}/transcoder"
        "${basis_universal_SOURCE_DIR}/zstd"
        "${bcdec_SOURCE_DIR}")

# The transcoder's own warnings are not this project's to fix.
set_source_files_properties(
        "${basis_universal_SOURCE_DIR}/transcoder/basisu_transcoder.cpp"
        "${basis_universal_SOURCE_DIR}/zstd/zstddeclib.c"
        PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")

add_library(eacp-models STATIC)

target_sources(eacp-models PRIVATE
        Animation/AnimationPlayer.cpp
        Animation/ArmBalance.cpp
        Animation/BodyChecks.cpp
        Animation/BodyFit.cpp
        Animation/BodyPose.cpp
        Animation/BodyRest.cpp
        Animation/BoneTurns.cpp
        Animation/FaceWeights.cpp
        Animation/FootHolds.cpp
        Animation/FootKeeper.cpp
        Animation/FootPlacing.cpp
        Animation/Footwork.cpp
        Animation/Gaze.cpp
        Animation/HairSwing.cpp
        Animation/HandLife.cpp
        Animation/HandShape.cpp
        Animation/HeldFeet.cpp
        Animation/Hierarchy.cpp
        Animation/HumanPerformer.cpp
        Animation/HumanoidBones.cpp
        Animation/IdleLife.cpp
        Animation/LimbReach.cpp
        Animation/LivingGaze.cpp
        Animation/Morph.cpp
        Animation/MotionChecks.cpp
        Animation/MotionKeys.cpp
        Animation/MotionTake.cpp
        Animation/Performance.cpp
        Animation/PerformanceAnalysis.cpp
        Animation/Pose.cpp
        Animation/PoseEvaluation.cpp
        Animation/PoseRecording.cpp
        Animation/PoseShaper.cpp
        Animation/PoseTransition.cpp
        Animation/PosedBounds.cpp
        Animation/RestAlignment.cpp
        Animation/Sampler.cpp
        Animation/Skeleton.cpp
        Animation/SkinPalette.cpp
        Animation/Staging.cpp
        Animation/StandingLeg.cpp
        Animation/StrikeAim.cpp
        Animation/TakeAnalysis.cpp
        Animation/TakeCatalogue.cpp
        Animation/TakeStrikes.cpp
        Animation/TimeCurve.cpp
        Animation/TravellingClip.cpp
        Animation/WeightTransfer.cpp
        Blender/BlendImport.cpp
        Blender/BlenderLocator.cpp
        Extraction/MaterialColours.cpp
        Extraction/MeshExtraction.cpp
        Files/AssetFiles.cpp
        Files/AssetProvenance.cpp
        Files/BundledAssets.cpp
        Geometry/MeshProcessing.cpp
        Geometry/VertexCurvature.cpp
        Import/GltfAnimations.cpp
        Import/GltfDequantizingNodes.cpp
        Import/GltfImporter.cpp
        Import/GltfLevelsOfDetail.cpp
        Import/GltfMaterials.cpp
        Import/GltfMeshes.cpp
        Import/GltfMeshopt.cpp
        Import/GltfScene.cpp
        Import/ImageDecode.cpp
        Import/ModelImporter.cpp
        Import/ObjImporter.cpp
        LevelOfDetail/LevelsOfDetail.cpp
        LevelOfDetail/MeshSimplification.cpp
        Lighting/AreaLights.cpp
        Lighting/Directions.cpp
        Lighting/HdrImage.cpp
        Lighting/LtcTableData.cpp
        Lighting/LumaWeightedResolve.cpp
        Lighting/NeutralEnvironment.cpp
        Lighting/ShadingTables.cpp
        Lighting/SheenBrdf.cpp
        Lighting/SpecularAntialiasing.cpp
        Lighting/SpecularBrdf.cpp
        Lighting/SphericalHarmonics.cpp
        Live/LiveModel.cpp
        Loading/LoadSequence.cpp
        Model/Extras.cpp
        Model/Material.cpp
        ModelFormat.cpp
        Physics/BoxCollision.cpp
        Physics/ChainContacts.cpp
        Physics/Collision.cpp
        Physics/ContactSolver.cpp
        Physics/Corrections.cpp
        Physics/HangingChains.cpp
        Physics/HitReaction.cpp
        Physics/JointSolver.cpp
        Physics/Ragdoll.cpp
        Physics/RagdollDescription.cpp
        Physics/RagdollJoining.cpp
        Physics/Rotations.cpp
        Physics/Shape.cpp
        Physics/World.cpp
        Physics/WorldSleeping.cpp
        Procedural/ColouredCube.cpp
        Procedural/ExtensionGallery.cpp
        Procedural/GroundAndCube.cpp
        Procedural/MaterialGrid.cpp
        Procedural/Quads.cpp
        Procedural/SkinnedStrip.cpp
        Procedural/Sphere.cpp
        Scene/CameraPath.cpp
        Scene/CollisionVolumes.cpp
        Scene/Markers.cpp
        Scene/ModelMerging.cpp
        Scene/PunctualLights.cpp
        Scene/SceneBuilding.cpp
        Scene/SceneCamera.cpp
        Shadows/ShadowMaths.cpp
        Textures/AverageColour.cpp
        Textures/BlockCompression.cpp
        Textures/Ktx2.cpp
        Threads/BoundedTasks.cpp
        Threads/Concurrently.cpp)

# The include root is Lib/, so code spells its includes
# <EACPModels/EACPModels.h>, the same shape as eacp's <eacp/GPU/GPU.h>.
target_include_directories(eacp-models PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

# Tools/blender/export_gltf.py goes into the library as a string, so opening a
# .blend exports with the pinned settings without the repo at hand.
set(export_script "${PROJECT_SOURCE_DIR}/Tools/blender/export_gltf.py")
set(generated_directory "${CMAKE_CURRENT_BINARY_DIR}/Generated")
file(READ "${export_script}" export_script_source)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${export_script}")
file(CONFIGURE
        OUTPUT "${generated_directory}/EACPModelsGenerated/ExportScript.h"
        CONTENT [=[#pragma once

#include <string_view>

namespace EACPModels::Generated
{
inline constexpr std::string_view exportScript = R"blenderscript(@export_script_source@)blenderscript";
}
]=]
        @ONLY)
target_include_directories(eacp-models PRIVATE "${generated_directory}")

target_link_libraries(eacp-models
        PUBLIC eacp-core
        PRIVATE eacp-models-import-dependencies ResEmbed)

set_default_target_setting(eacp-models)
add_ide_sources(eacp-models)
eacp_enable_unity_build(eacp-models)

# Each keeps a private stb_image implementation, so they stay out of the unity
# batches, as eacp's ImageStb.cpp does.
set_source_files_properties(Import/ImageDecode.cpp Lighting/HdrImage.cpp
        PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# GCC 15's jump threading miscompiles stb's Radiance reader at -O2 (x86_64):
# every scanline after the first is left unread.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(Import/ImageDecode.cpp Lighting/HdrImage.cpp
            PROPERTIES COMPILE_OPTIONS -fno-thread-jumps)
endif ()

# eacp_models_bundle_assets and blender_export_assets, for this project's apps and
# any that add the library.
include("${PROJECT_SOURCE_DIR}/CMake/BundleAssets.cmake")
include("${PROJECT_SOURCE_DIR}/CMake/BlenderExport.cmake")
