set(CMAKE_FOLDER EACPModels)

add_subdirectory(EACPModels)

if (EACP_HAS_GPU)
    # The renderer links the blocks, so they come first.
    add_subdirectory(EACPModelsBlocks)

    if (EACP_MODELS_BUILD_RENDER)
        add_subdirectory(EACPModelsRender)
        add_subdirectory(EACPModelsUI)
    endif ()
endif ()
