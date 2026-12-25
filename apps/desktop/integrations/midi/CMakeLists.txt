# MIDI input ports of the system for MIDI controllers: CoreMIDI (macOS), the Windows
# multimedia API (winmm); no further dependency. Other systems have no MIDI input yet.
if(APPLE)
    set(FUSION_MIDI_SYSTEM core_midi_input.cpp)
elseif(WIN32)
    set(FUSION_MIDI_SYSTEM winmm_midi_input.cpp)
else()
    set(FUSION_MIDI_SYSTEM no_midi_input.cpp)
endif()
add_library(fusion_midi_system STATIC
    system_midi_input.h
    ${FUSION_MIDI_SYSTEM})
target_include_directories(fusion_midi_system PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_midi_system PUBLIC fusion_midi fusion_core Qt6::Core)
if(APPLE)
    target_link_libraries(fusion_midi_system PRIVATE "-framework CoreMIDI" "-framework CoreFoundation")
elseif(WIN32)
    target_link_libraries(fusion_midi_system PRIVATE winmm)
endif()
fusion_set_warnings(fusion_midi_system)
