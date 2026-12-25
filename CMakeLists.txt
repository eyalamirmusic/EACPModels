cmake_minimum_required(VERSION 3.31)

if (CMAKE_SYSTEM_NAME STREQUAL "Android" AND NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/CMake/AndroidToolchain.cmake")
endif ()

project(EACPModels VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME NO)
endif ()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

include(CPM)

find_package(eacp REQUIRED)

# eacp runs this for itself only when it is the top-level project: the Apple
# deployment target and the libc++ transitive-include flag.
if (PROJECT_IS_TOP_LEVEL)
    eacp_default_setup()
endif ()

# In a unity batch every source is an include, so GCC warns about each type
# holding an anonymous-namespace one. eacp's own option covers only eacp.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(
            "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<BOOL:$<TARGET_PROPERTY:UNITY_BUILD>>>:-Wno-subobject-linkage>")
endif ()

# Off for a game that draws through eacp-models-blocks or a renderer of its
# own: the PBR renderer, its demos and its suite are then not built.
option(EACP_MODELS_BUILD_RENDER
        "Build eacp-models-render, the PBR renderer" ON)

add_subdirectory(Lib)

option(EACP_MODELS_ENABLE_EXAMPLES "Build the EACPModels demo apps"
        ${PROJECT_IS_TOP_LEVEL})
option(EACP_MODELS_ENABLE_TESTS "Build the EACPModels tests"
        ${PROJECT_IS_TOP_LEVEL})

# The demos draw through eacp's GPU module, which eacp builds only where it has
# a GPU backend: EACP_HAS_GPU, published to the cache once eacp is added.
if (EACP_MODELS_ENABLE_EXAMPLES AND EACP_HAS_GPU)
    add_subdirectory(Apps)
endif ()

if (EACP_MODELS_ENABLE_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif ()
