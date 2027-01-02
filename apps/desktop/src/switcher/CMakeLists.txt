add_library(fusion_switcher STATIC
    program_state.h
    program_state.cpp
    frame_rate_meter.h
    frame_rate_meter.cpp
    program_output.h
    program_output.cpp
    switcher.h
    switcher.cpp
    transition_look.h
    transition_look.cpp)

target_include_directories(fusion_switcher PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_switcher PUBLIC fusion_application fusion_core Qt6::Core Qt6::Multimedia)
fusion_set_warnings(fusion_switcher)
