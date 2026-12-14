add_library(fusion_scenes STATIC
    scene_source.h
    scene_manager.h
    scene_manager.cpp)

target_include_directories(fusion_scenes PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_scenes PUBLIC fusion_switcher fusion_inputs fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_scenes)
