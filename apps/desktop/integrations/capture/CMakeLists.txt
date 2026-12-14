# Window capture input (Milestone 7j) and windows above other applications. macOS only so
# far: ScreenCaptureKit and AppKit, both part of the system. Elsewhere window inputs say that
# this build cannot capture windows.
add_library(fusion_capture STATIC
    window_level.h
    screen_capture_kit.h)
target_include_directories(fusion_capture PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_capture PUBLIC fusion_gstreamer fusion_application fusion_core Qt6::Core Qt6::Gui)
if(APPLE)
    enable_language(OBJCXX)
    target_sources(fusion_capture PRIVATE window_level.mm screen_capture_kit.mm)
    set_source_files_properties(window_level.mm screen_capture_kit.mm PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc" SKIP_AUTOMOC ON)
    set_target_properties(fusion_capture PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
    target_link_libraries(fusion_capture PRIVATE "-framework AppKit" "-framework ScreenCaptureKit"
        "-framework CoreMedia" "-framework CoreVideo" "-framework CoreGraphics")
else()
    target_sources(fusion_capture PRIVATE window_level.cpp)
endif()
