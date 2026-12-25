add_library(fusion_application STATIC
    input_definition.h
    input_definition.cpp
    picture_placement.h
    picture_placement.cpp
    project.h
    transition_settings.h
    audio_settings.h
    audio_settings.cpp
    output_settings.h
    output_settings.cpp
    ptz_camera.h
    ptz_camera.cpp
    scene_definition.h
    scene_definition.cpp
    transition_settings.cpp
    text_input.h
    text_input.cpp
    playlist.h
    playlist.cpp
    slideshow.h
    slideshow.cpp
    project.cpp
    project_repository.h
    project_repository.cpp
    project_serializer.h
    project_serializer.cpp
    project_manager.h
    project_manager.cpp
    project_recovery.h
    project_recovery.cpp)

target_include_directories(fusion_application PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_application PUBLIC fusion_core fusion_storage Qt6::Core Qt6::Sql)
fusion_set_warnings(fusion_application)
