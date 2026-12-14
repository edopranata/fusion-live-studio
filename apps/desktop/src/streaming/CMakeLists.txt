add_library(fusion_streaming STATIC
    stream_connection.h
    stream_connection.cpp
    streaming_manager.h
    streaming_manager.cpp
    ndi_output.h
    ndi_output.cpp)

target_include_directories(fusion_streaming PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_streaming PUBLIC fusion_output fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_streaming)
