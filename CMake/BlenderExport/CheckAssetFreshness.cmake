# cmake -DRECIPE=<file> -P CheckAssetFreshness.cmake
#
# The test blender_add_asset_freshness_test registers: fails when a committed
# .glb does not record the source, dependencies, options and encoders it
# should have been exported from. Needs no Blender. RECIPE sets ASSET,
# ASSET_SOURCE, ASSET_DEPENDS, ASSET_OPTIONS, ASSET_ENCODERS and EXPORT_SCRIPT,
# which is empty unless the exporter's hash is checked too.

include("${CMAKE_CURRENT_LIST_DIR}/AssetProvenance.cmake")
include("${RECIPE}")

cmake_path(GET ASSET FILENAME asset_name)
cmake_path(GET ASSET_SOURCE FILENAME source_name)

if (NOT EXISTS "${ASSET}")
    message(FATAL_ERROR "${ASSET} is missing: build with Blender present to "
            "export ${source_name}, and commit it")
endif ()

blender_read_recorded_provenance(recorded "${ASSET}")

if (recorded STREQUAL "")
    message(FATAL_ERROR "${asset_name} records no provenance: export it from "
            "${source_name} through blender_export_assets")
endif ()

blender_expected_provenance(expected
        SOURCE "${ASSET_SOURCE}"
        EXPORT_SCRIPT "${EXPORT_SCRIPT}"
        DEPENDS ${ASSET_DEPENDS}
        OPTIONS ${ASSET_OPTIONS}
        ENCODERS ${ASSET_ENCODERS})
blender_provenance_differences(differences "${expected}" "${recorded}")

if (NOT differences STREQUAL "")
    list(JOIN differences ", " fields)
    message(FATAL_ERROR "${asset_name} is stale: its ${fields} differ from "
            "${source_name} now. Build with Blender present to export it "
            "again, and commit it.")
endif ()

message(STATUS "${asset_name} is current with ${source_name}")
