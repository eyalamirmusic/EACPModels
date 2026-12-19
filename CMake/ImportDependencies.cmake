include(CPM)

# CPM forwards QUIET to FetchContent_Populate for DOWNLOAD_ONLY packages.
set(import_fetch_quiet QUIET)
if (EACP_VERBOSE_CONFIGURE)
    set(import_fetch_quiet "")
endif ()

CPMAddPackage(
        NAME cgltf
        GITHUB_REPOSITORY jkuhlmann/cgltf
        GIT_TAG 85cd62382dfea638278962690cf515023f33ed00
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})

# Match eacp/CMake/FindStb.cmake so CPM can reuse its checkout on Linux and web.
CPMAddPackage(
        NAME stb
        GITHUB_REPOSITORY nothings/stb
        GIT_TAG 4e9b368bfc071e97206ea5c6adba68dd0cbf8897
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})

CPMAddPackage(
        NAME mikktspace
        GITHUB_REPOSITORY mmikk/MikkTSpace
        GIT_TAG 3e895b49d05ea07e4c2133156cfa94369e19e409
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})

# Past v1.3, at #1111: v1.3 takes MSVC's NEON intrinsics under clang-cl on
# ARM64, which lld-link cannot resolve. Only the decoder sources are compiled
# (EXT/KHR_meshopt_compression).
CPMAddPackage(
        NAME meshoptimizer
        GITHUB_REPOSITORY zeux/meshoptimizer
        GIT_TAG 8547fc321b782a2235dfc14c65a346a640544cd8
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})

# KTX2 (KHR_texture_basisu): only the transcoder and its Zstandard decoder are
# compiled, which turn Basis payloads into BC4, BC5, BC7 or BC6H and unpack
# Zstandard-supercompressed levels. The release is the one assets are encoded
# with (CMake/Basisu.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/Basisu.cmake")

CPMAddPackage(
        NAME basis_universal
        GITHUB_REPOSITORY BinomialLLC/basis_universal
        GIT_TAG ${EACP_MODELS_BASISU_TAG}
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})

# The CPU decoder of every BC format, for devices without block compression.
CPMAddPackage(
        NAME bcdec
        GITHUB_REPOSITORY iOrange/bcdec
        GIT_TAG 80859ed3b7afb1c527a2a99d70c61457bea72d0c
        DOWNLOAD_ONLY YES
        ${import_fetch_quiet})
