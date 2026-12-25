# MIDI controllers: messages, mappings to actions, learn mode. The ports of the system are
# in integrations/midi.
add_library(fusion_midi STATIC
    midi_message.h
    midi_message.cpp
    midi_mapping.h
    midi_mapping.cpp
    midi_input.h
    midi_controller.h
    midi_controller.cpp)

target_include_directories(fusion_midi PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_midi PUBLIC fusion_core Qt6::Core)
fusion_set_warnings(fusion_midi)
