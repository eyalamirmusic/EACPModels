eacp_add_app(Human
        Main.cpp
        HumanSequence.cpp
        HumanView.cpp
        LivingPerson.cpp
        MovementReport.cpp
        Studio.cpp
        BUNDLE_ID com.eacpmodels.human
        DISPLAY_NAME "Human"
        DESCRIPTION "One person breathes, looks about and walks in a softly lit studio: captured motion with planted feet, a living gaze, blinks and fingers. ${EACP_MODELS_HUMAN_TOUCH_HINT}")

target_link_libraries(Human PRIVATE eacp-models-ui)
set_target_properties(Human PROPERTIES MACOSX_BUNDLE TRUE)

# A page carries the person inside itself and a phone holds her in memory, so
# they embed a light file: the same person with smaller textures, simpler
# clothes and fewer, wider cards of hair.
set(light_by_default OFF)

if (IOS OR ANDROID OR EMSCRIPTEN)
    set(light_by_default ON)
endif ()

option(HUMAN_LIGHT_ASSET
        "Embed the light person the web and phones use" ${light_by_default})

set(person Human.glb)

if (HUMAN_LIGHT_ASSET)
    set(person HumanLight.glb)
    target_compile_definitions(Human PRIVATE HUMAN_LIGHT_ASSET=1)
endif ()

# Neither file is exported by the build: Assets/src/HumanBase.py needs source
# files that have to be downloaded by hand. docs/human.md says how to run it.
eacp_models_bundle_assets(Human ALL_PLATFORMS
        DIRECTORY "${EACP_MODELS_ASSET_DIRECTORY}"
        FILES ${person} HumanMoves.glb)

eacp_set_gui_subsystem(Human)
set_default_target_setting(Human)
eacp_enable_unity_build(Human)
