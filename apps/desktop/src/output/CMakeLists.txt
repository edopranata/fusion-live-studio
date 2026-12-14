add_library(fusion_output STATIC
    output_sink.h
    output_sink.cpp
    drop_monitor.h
    drop_monitor.cpp
    remuxer.h
    timestamp_mapper.h
    timestamp_mapper.cpp)

target_include_directories(fusion_output PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_output PUBLIC fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_output)
