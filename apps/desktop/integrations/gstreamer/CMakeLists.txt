add_library(fusion_gstreamer STATIC
    gst_runtime.h
    gst_runtime.cpp
    gst_frame_converter.h
    gst_frame_converter.cpp
    device_monitor.h
    device_monitor.cpp
    asio_devices.h
    asio_devices.cpp
    device_in_use.h
    camera_sound.h
    camera_sound.cpp
    gst_input_source.h
    gst_input_source.cpp
    gst_input_source_factory.h
    gst_input_source_factory.cpp
    gst_utils.h
    gst_utils.cpp
    sample_hub.h
    sample_hub.cpp
    audio_thread_priority.h
    audio_thread_priority.cpp
    gst_audio_engine.h
    gst_audio_engine.cpp
    bgra_to_nv12.h
    bgra_to_nv12.cpp
    gst_program_output.h
    program_layers.h
    program_layers.cpp
    gst_program_output.cpp
    gst_scene_source.h
    gst_scene_source.cpp
    gst_output_sink.h
    gst_output_sink.cpp
    gst_remuxer.h
    gst_remuxer.cpp
    gst_ndi.h
    gst_ndi.cpp
    page_renderer.h
    window_capture.h
    picture_placer.h
    picture_placer.cpp
    picture_style.h
    picture_style.cpp
    overlay_picture.h
    overlay_picture.cpp
    sound_picture.h
    sound_picture.cpp
    webrtc_guest.h
    webrtc_guest.cpp
    virtual_camera.h
    virtual_camera.cpp)

target_include_directories(fusion_gstreamer PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_gstreamer
    PUBLIC fusion_output fusion_audio fusion_scenes fusion_inputs fusion_switcher fusion_core Qt6::Core Qt6::Multimedia PkgConfig::GSTREAMER)
fusion_set_warnings(fusion_gstreamer)
target_link_libraries(fusion_gstreamer PUBLIC fusion_guest)
if(WIN32)
    # The virtual camera: its shared memory and the Media Foundation registration.
    # advapi32 also for the ASIO driver list (registry).
    target_link_libraries(fusion_gstreamer PRIVATE fusion_vcam_shared mfplat mfuuid ole32 advapi32 setupapi)
endif()
if(FUSION_HAS_WEBRTC)
    target_link_libraries(fusion_gstreamer PRIVATE PkgConfig::GST_WEBRTC)
    target_compile_definitions(fusion_gstreamer PRIVATE FUSION_HAS_WEBRTC=1)
endif()

# Whether a camera is open in another application: AVFoundation on macOS (part of the system).
if(APPLE)
    enable_language(OBJCXX)
    target_sources(fusion_gstreamer PRIVATE device_in_use.mm)
    set_source_files_properties(device_in_use.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc" SKIP_AUTOMOC ON)
    set_target_properties(fusion_gstreamer PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
    target_link_libraries(fusion_gstreamer PRIVATE "-framework AVFoundation" "-framework Foundation")
else()
    target_sources(fusion_gstreamer PRIVATE device_in_use.cpp)
endif()

# Per-pixel loops for every video frame: fast in debug builds too.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set_source_files_properties(bgra_to_nv12.cpp sound_picture.cpp PROPERTIES COMPILE_OPTIONS "-O3")
endif()
