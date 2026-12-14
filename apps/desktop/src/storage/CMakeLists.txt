add_library(fusion_storage STATIC
    database.h
    database.cpp
    migrations.h
    migrations.cpp)

target_include_directories(fusion_storage PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_storage PUBLIC fusion_core Qt6::Core Qt6::Sql)
fusion_set_warnings(fusion_storage)

# SQL migrations are embedded so the application never depends on files next to the binary.
qt_add_resources(fusion_storage "fusion_migrations"
    PREFIX "/database"
    BASE "${PROJECT_SOURCE_DIR}/database"
    FILES
        "${PROJECT_SOURCE_DIR}/database/migrations/0001_initial_schema.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0002_inputs.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0003_transition.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0004_scenes.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0005_audio.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0006_outputs.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0007_recording_conversion.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0008_audio_routing.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0009_ptz_cameras.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0010_stream_destinations.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0011_input_groups.sql"
        "${PROJECT_SOURCE_DIR}/database/migrations/0012_program_layers.sql")
