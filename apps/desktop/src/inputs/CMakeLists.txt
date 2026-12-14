add_library(fusion_inputs STATIC
    input_source.h
    input_source.cpp
    input_source_factory.h
    input_manager.h
    input_manager.cpp
    page_keys.h
    page_keys.cpp)

target_include_directories(fusion_inputs PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_inputs PUBLIC fusion_application fusion_core Qt6::Core Qt6::Multimedia)
fusion_set_warnings(fusion_inputs)
