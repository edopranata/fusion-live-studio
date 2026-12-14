add_library(fusion_ptz STATIC
    ptz_adapter.h
    ptz_adapter.cpp
    ptz_manager.h
    ptz_manager.cpp)

target_include_directories(fusion_ptz PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_ptz PUBLIC fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_ptz)
