add_library(fusion_replay STATIC
    replay_manager.h
    replay_manager.cpp)

target_include_directories(fusion_replay PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_replay PUBLIC fusion_output fusion_inputs fusion_application
    fusion_core Qt6::Core)
fusion_set_warnings(fusion_replay)
