add_library(fusion_recording STATIC
    recording_manager.h
    recording_manager.cpp)

target_include_directories(fusion_recording PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_recording PUBLIC fusion_output fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_recording)
