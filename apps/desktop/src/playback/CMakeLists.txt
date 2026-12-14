add_library(fusion_playback STATIC
    playback_director.h
    playback_director.cpp)

target_include_directories(fusion_playback PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_playback PUBLIC fusion_inputs fusion_switcher fusion_application
    fusion_core Qt6::Core)
fusion_set_warnings(fusion_playback)
