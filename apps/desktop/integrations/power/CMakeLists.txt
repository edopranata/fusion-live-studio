# Keeps the display awake while the application runs (no screensaver or display sleep).
# macOS: IOKit; Windows: kernel32; Linux: Qt D-Bus (org.freedesktop.ScreenSaver or the
# GNOME session manager) when Qt D-Bus is available.
# Also: no power throttling of the process in the background (Windows, process_speed).
add_library(fusion_power STATIC
    display_sleep_inhibitor.h
    display_sleep_inhibitor.cpp
    process_speed.h
    process_speed.cpp)
target_include_directories(fusion_power PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_power PUBLIC fusion_core Qt6::Core)
if(APPLE)
    target_link_libraries(fusion_power PRIVATE "-framework IOKit" "-framework CoreFoundation")
elseif(UNIX)
    find_package(Qt6 COMPONENTS DBus QUIET)
    if(Qt6DBus_FOUND)
        target_link_libraries(fusion_power PRIVATE Qt6::DBus)
        target_compile_definitions(fusion_power PRIVATE FUSION_HAS_DBUS)
    else()
        message(WARNING "Qt D-Bus not found: the display may sleep during production.")
    endif()
endif()
fusion_set_warnings(fusion_power)
