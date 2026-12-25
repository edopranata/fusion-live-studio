add_library(fusion_core STATIC
    error.h
    error.cpp
    result.h
    logging.h
    logging.cpp
    app_settings.h
    app_settings.cpp
    serial_executor.h
    serial_executor.cpp
    secret_store.h
    secret_store.cpp
    resource_monitor.h
    resource_monitor.cpp
    health_report.h
    health_report.cpp
    preflight.h
    preflight.cpp
    countdown.h
    countdown.cpp
    folder_usage.h
    folder_usage.cpp
    shutdown_watchdog.h
    shutdown_watchdog.cpp
    lag_stats.h
    lag_stats.cpp
    build_info.h
    build_info.cpp)

target_include_directories(fusion_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_core PUBLIC Qt6::Core)
fusion_set_warnings(fusion_core)
if(WIN32)
    target_link_libraries(fusion_core PRIVATE psapi iphlpapi)
endif()
